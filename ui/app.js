(() => {
  "use strict";

  const hudSpiritChip = document.getElementById("hud-spirit-chip");
  const hudGuardChip = document.getElementById("hud-guard-chip");
  const hudHhChip = document.getElementById("hud-hh-chip");
  const hudMapChip = document.getElementById("hud-map-chip");
  const hudCharmsRow = document.getElementById("hud-charms-row");
  const hudEsRow = document.getElementById("hud-es-row");
  const hudEsText = document.getElementById("hud-es-text");
  const hudEsFill = document.getElementById("hud-es-fill");
  const hudLevel = document.getElementById("hud-level");
  const hudXpText = document.getElementById("hud-xp-text");
  const hudXpFill = document.getElementById("hud-xp-fill");
  const hudPtsBadge = document.getElementById("hud-pts-badge");
  const skillsSpiritBadge = document.getElementById("skills-spirit-badge");

  const panelBackdrop = document.getElementById("panel-backdrop");
  const panelHeaderMeta = document.getElementById("panel-header-meta");
  const panelBuildWarning = document.getElementById("panel-build-warning");
  const panelToast = document.getElementById("panel-toast");
  const tabBtnSkills = document.getElementById("tab-btn-skills");
  const tabBtnTree = document.getElementById("tab-btn-tree");
  const tabBtnGear = document.getElementById("tab-btn-gear");
  const tabBtnMaps = document.getElementById("tab-btn-maps");
  const tabPanelSkills = document.getElementById("tab-panel-skills");
  const tabPanelTree = document.getElementById("tab-panel-tree");
  const tabPanelGear = document.getElementById("tab-panel-gear");
  const tabPanelMaps = document.getElementById("tab-panel-maps");
  const targetIndicator = document.getElementById("target-indicator");
  const slotsList = document.getElementById("slots-list");
  const inventoryList = document.getElementById("inventory-list");
  const statsGrid = document.getElementById("stats-grid");
  const uncutBlock = document.getElementById("uncut-block");
  const uncutList = document.getElementById("uncut-list");
  const uncutDetail = document.getElementById("uncut-detail");
  const btnClose = document.getElementById("btn-close");

  const UI_PROTOCOL_VERSION = 3;

  // 결정 283: 고해상도 UI 배율. 뷰가 게임 해상도로 만들어지고 CSS 픽셀이 화면 픽셀과 1:1이라,
  // 화면 세로 1080을 기준으로 키운다(1080 이하는 1배). INI [UI] AutoScale·ScaleMultiplier가 조절한다.
  // 레이아웃을 바꾸지 않도록 transform으로 키우고, 키운 뒤에도 화면 안에 들어가게 패널 크기를 배율로 나눈다.
  const BASE_UI_HEIGHT = 1080;
  let uiScaleSettings = { auto: true, multiplier: 1 };
  // 적 ES 막대의 1080p 기준 위치(style.css .enemy-es-root top). 스카이림 나침반 바로 아래.
  const BASE_ENEMY_ES_TOP = 92;
  let appliedUiKey = "";

  function computeUiScale() {
    const height = Number(window.innerHeight) || BASE_UI_HEIGHT;
    const auto = uiScaleSettings.auto ? Math.max(1, height / BASE_UI_HEIGHT) : 1;
    const raw = auto * uiScaleSettings.multiplier;
    return Math.min(4, Math.max(0.5, Math.round(raw * 100) / 100));
  }

  function applyUiScale() {
    const s = computeUiScale();
    // 나침반은 화면 세로에 비례하고 ScaleMultiplier를 따르지 않으므로, 적 ES 막대의 높이 위치는 세로 비율로만 정한다.
    const height = Number(window.innerHeight) || BASE_UI_HEIGHT;
    const esTop = Math.round(BASE_ENEMY_ES_TOP * Math.max(1, height / BASE_UI_HEIGHT));
    const key = `${s}|${esTop}`;
    if (key === appliedUiKey) return;
    appliedUiKey = key;
    const hud = document.getElementById("hud-root");
    const enemyEs = document.getElementById("enemy-es-root");
    const shell = document.querySelector(".panel-shell");
    if (s === 1) {
      for (const node of [hud, enemyEs, shell]) {
        if (!node) continue;
        node.style.transform = "";
        node.style.transformOrigin = "";
      }
      if (hud) { hud.style.left = ""; hud.style.bottom = ""; }
      if (shell) { shell.style.width = ""; shell.style.height = ""; shell.style.flexShrink = ""; }
    } else {
      if (hud) {
        hud.style.transformOrigin = "left bottom";
        hud.style.transform = `scale(${s})`;
        hud.style.left = `${Math.round(24 * s)}px`;
        hud.style.bottom = `${Math.round(24 * s)}px`;
      }
      if (enemyEs) {
        enemyEs.style.transformOrigin = "top center";
        enemyEs.style.transform = `translateX(-50%) scale(${s})`;
      }
      if (shell) {
        shell.style.transformOrigin = "center center";
        shell.style.transform = `scale(${s})`;
        shell.style.width = `min(1460px, ${(96 / s).toFixed(3)}vw)`;
        shell.style.height = `min(880px, ${(93 / s).toFixed(3)}vh)`;
        // 배율이 1보다 작으면 레이아웃 폭이 화면보다 넓을 수 있다. flex가 먼저 줄이면 transform 뒤 크기가 의도보다 작아진다.
        shell.style.flexShrink = "0";
      }
    }
    if (enemyEs) enemyEs.style.top = esTop === BASE_ENEMY_ES_TOP ? "" : `${esTop}px`;
    // 트리 캔버스는 화면 크기를 다시 재서 내부 해상도를 맞춘다.
    window.dispatchEvent(new Event("resize"));
  }

  function updateUiScaleSettings(data) {
    const src = data && data.uiScale;
    if (src && typeof src === "object") {
      const m = Number(src.multiplier);
      uiScaleSettings = {
        auto: src.auto !== false,
        multiplier: Number.isFinite(m) && m > 0 ? m : 1
      };
    }
    applyUiScale();
  }

  // applyUiScale은 배율·위치가 그대로면 바로 끝나므로, 자기가 보내는 resize로 다시 불려도 반복되지 않는다.
  window.addEventListener("resize", applyUiScale);
  const treeBuildId = window.POE_TREE?.meta?.buildId;
  const uiBuildId = typeof treeBuildId === "string" ? treeBuildId : "";

  // 검수 M4: app.js와 tree.js가 단일 공용 reqId 카운터를 공유해 탭 간 요청 번호 충돌을 방지한다.
  let sharedReqId = 1;
  window.poeNextReqId = () => sharedReqId++;
  window.poeSendCommand = (payload) => {
    if (typeof window.poeCommand === "function") {
      window.poeCommand(JSON.stringify({ ...payload, buildId: uiBuildId, uiProtocol: UI_PROTOCOL_VERSION }));
    }
  };

  let activeTab = "skills";
  let lastPanelData = null;
  let requestedBuildCheck = false;
  let lastManualTabSwitchAt = 0;
  let selectedTarget = null; // { mode: "equip"|"socket", slot: number, spellIdx: number, label: string }
  let pickerSource = "gems"; // "gems" | "nativeSpells"
  let nativeSpellFilter = "all"; // "all" | "projectile" | "area"

  function sendCommand(payload) {
    window.poeSendCommand(payload);
  }

  function applyActiveTab(tab) {
    activeTab = tab === "tree" ? "tree" : (tab === "gear" ? "gear" : (tab === "maps" ? "maps" : "skills"));
    const isSkills = activeTab === "skills";
    const isTree = activeTab === "tree";
    const isGear = activeTab === "gear";
    const isMaps = activeTab === "maps";
    const visible = !panelBackdrop.classList.contains("hidden");

    tabBtnSkills.classList.toggle("active", isSkills);
    tabBtnTree.classList.toggle("active", isTree);
    if (tabBtnGear) tabBtnGear.classList.toggle("active", isGear);
    if (tabBtnMaps) tabBtnMaps.classList.toggle("active", isMaps);
    tabPanelSkills.classList.toggle("hidden", !isSkills);
    tabPanelTree.classList.toggle("hidden", !isTree);
    if (tabPanelGear) tabPanelGear.classList.toggle("hidden", !isGear);
    if (tabPanelMaps) tabPanelMaps.classList.toggle("hidden", !isMaps);

    if (window.poeTreeModule && typeof window.poeTreeModule.setActive === "function") {
      window.poeTreeModule.setActive(isTree && visible);
    }
    if (window.poeGearModule && typeof window.poeGearModule.setActive === "function") {
      window.poeGearModule.setActive(isGear && visible);
    }
    if (window.poeMapsModule && typeof window.poeMapsModule.setActive === "function") {
      window.poeMapsModule.setActive(isMaps && visible);
    }
  }

  tabBtnSkills.onclick = () => {
    lastManualTabSwitchAt = Date.now();
    applyActiveTab("skills");
    sendCommand({ op: "switchTab", tab: "skills" });
  };

  tabBtnTree.onclick = () => {
    lastManualTabSwitchAt = Date.now();
    applyActiveTab("tree");
    sendCommand({ op: "switchTab", tab: "tree" });
  };

  if (tabBtnGear) {
    tabBtnGear.onclick = () => {
      lastManualTabSwitchAt = Date.now();
      applyActiveTab("gear");
      sendCommand({ op: "switchTab", tab: "gear" });
    };
  }

  if (tabBtnMaps) {
    tabBtnMaps.onclick = () => {
      lastManualTabSwitchAt = Date.now();
      applyActiveTab("maps");
      sendCommand({ op: "switchTab", tab: "maps" });
    };
  }

  function kindBadge(kind) {
    switch (kind) {
      case "attack": return { text: "공격", cls: "badge-attack" };
      case "attack_melee": return { text: "근접 공격", cls: "badge-attack" };
      case "attack_projectile": return { text: "투사체 공격", cls: "badge-attack" };
      case "attack_bow": return { text: "활 공격", cls: "badge-attack" };
      case "trigger": return { text: "발동", cls: "badge-trigger" };
      case "spell": return { text: "주문", cls: "badge-spell" };
      case "nativeSpell": return { text: "내 마법", cls: "badge-native-spell" };
      case "support": return { text: "보조", cls: "badge-support" };
      case "aura": return { text: "오라", cls: "badge-aura" };
      case "herald": return { text: "전령", cls: "badge-herald" };
      case "guard": return { text: "가드", cls: "badge-guard" };
      default: return { text: "젬", cls: "" };
    }
  }

  function isAttackKind(kind) {
    return kind === "attack" || kind === "attack_melee" || kind === "attack_projectile" || kind === "attack_bow";
  }

  function el(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined && text !== null) node.textContent = String(text);
    return node;
  }

  function revalidateSelectedTarget(data) {
    if (!selectedTarget) return;
    const slots = (data && data.slots) || [];
    const slot = slots[selectedTarget.slot];
    if (!slot) {
      selectedTarget = null;
      return;
    }
    if (selectedTarget.mode === "equip") {
      if (slot.occupied) {
        selectedTarget = null;
      }
      return;
    }
    if (!slot.occupied || !slot.gem) {
      selectedTarget = null;
      return;
    }
    if (selectedTarget.spellIdx < 0) {
      const used = (slot.gem.socketedGems || []).length;
      if (used >= slot.gem.socketCount) {
        selectedTarget = null;
      }
      return;
    }
    const spells = slot.gem.socketedGems || [];
    if (selectedTarget.spellIdx >= spells.length) {
      selectedTarget = null;
      return;
    }
    const sp = spells[selectedTarget.spellIdx];
    if ((sp.socketedGems || []).length >= sp.socketCount) {
      selectedTarget = null;
    }
  }

  function updateTargetIndicator() {
    if (!selectedTarget) {
      targetIndicator.textContent = "장착 대상을 먼저 선택하세요";
    } else if (selectedTarget.mode === "equip") {
      targetIndicator.textContent = `선택됨: ${selectedTarget.label} (오른쪽 [내 마법] 또는 [보유 젬] 클릭)`;
    } else if (selectedTarget.meta) {
      targetIndicator.textContent =
        `선택됨: ${selectedTarget.label} (오른쪽 [내 스카이림 마법]에서 주문, [보유 젬]에서 보조 클릭)`;
    } else {
      targetIndicator.textContent = `선택됨: ${selectedTarget.label} (오른쪽 인벤토리 젬 클릭)`;
    }
  }

  function formatSkillCost(stats, bloodMagic) {
    if (stats.lifeCost > 0 || bloodMagic) {
      return stats.manaCost > 0
        ? `마나 비용 ${stats.manaCost} + 생명 비용 ${stats.lifeCost}`
        : `생명 비용 ${stats.lifeCost}`;
    }
    return `마나 비용 ${stats.manaCost}`;
  }

  function displayGemReason(element, gem) {
    if (gem.reason) {
      element.style.opacity = "0.6";
      element.appendChild(el("span", "section-sub", gem.reason));
    }
  }

  // P4b-3 작업 순서 6: 메타·버프 칸의 실행 상태(MetaRuntime·BuffRuntime 뷰). 패널 렌더와 실시간 갱신이 같이 쓴다.
  // 뷰는 게임에서 0.25초마다 맞춰지므로, 칸 젬·담긴 주문과 아직 맞지 않으면 "계산 중"으로 둔다.
  function runtimeLine(node, text, extraCls) {
    node.appendChild(el("div", extraCls ? `slot-stats-line ${extraCls}` : "slot-stats-line", text));
  }

  function runtimeTrack(node, value, max, fillCls) {
    const track = el("div", "runtime-track");
    const fill = el("div", `runtime-fill ${fillCls}`);
    const ratio = max > 0 ? Math.max(0, Math.min(1, value / max)) : 0;
    fill.style.width = `${Math.round(ratio * 1000) / 10}%`;
    track.appendChild(fill);
    node.appendChild(track);
  }

  function findMetaChildView(slot, child, idx) {
    const m = slot.meta;
    if (!m || m.pending || !Array.isArray(m.children)) return null;
    return m.children.find(c => c.socketIndex === idx && c.bindingId === child.gemId) || null;
  }

  function fillMetaChildStatus(node, slot, child, idx) {
    node.classList.remove("runtime-error", "runtime-pending");
    if (child.reason) {
      node.textContent = child.reason;
      node.classList.add("runtime-error");
      return;
    }
    const m = slot.meta;
    if (m && !m.pending && !m.valuesLoaded) {
      node.textContent = "발동 안 함";
      node.classList.add("runtime-error");
      return;
    }
    const v = findMetaChildView(slot, child, idx);
    if (!v) {
      node.textContent = "계산 중…";
      node.classList.add("runtime-pending");
      return;
    }
    if (!v.valid) {
      node.textContent = v.reason || "발동할 수 없음";
      node.classList.add("runtime-error");
      return;
    }
    node.textContent = `발동 대상 · 피해 ×${v.damageScale} · 마나 ×${v.manaCostMult} · 시전 ${v.chargeSeconds}초`;
  }

  function fillMetaRuntime(node, slot) {
    const m = slot.meta;
    if (m.pending) {
      runtimeLine(node, "메타 에너지 계산 중…", "runtime-pending");
      return;
    }
    if (!m.valuesLoaded) {
      runtimeLine(node, "메타 젬 수치를 읽지 못해 에너지가 쌓이지 않고 발동하지 않습니다.", "runtime-error");
      return;
    }
    const energy = Number(m.energy) || 0;
    const maxEnergy = Number(m.maxEnergy) || 0;
    const parts = [`에너지 ${energy} / ${maxEnergy}`, `발동 ${m.triggers ?? 0}회`];
    if ((m.skippedForMagicka ?? 0) > 0) parts.push(`매지카 부족으로 건너뜀 ${m.skippedForMagicka}회`);
    runtimeLine(node, parts.join(" · "));
    runtimeTrack(node, energy, maxEnergy, "runtime-fill-meta");

    const nativeChildren = (slot.gem.socketedGems || [])
      .map((child, idx) => ({ child, idx }))
      .filter(({ child }) => child.kind === "nativeSpell");
    if (nativeChildren.length === 0) {
      runtimeLine(node, "담긴 스카이림 원본 주문이 없어 발동하지 않습니다. [+ 주문·보조 담기]로 연결하세요.", "runtime-empty");
    } else {
      const views = nativeChildren.map(({ child, idx }) => findMetaChildView(slot, child, idx));
      if (views.every(v => v !== null) && !views.some(v => v.valid)) {
        runtimeLine(node, "발동할 수 있는 원본 주문이 없습니다. 아래 사유를 확인하세요.", "runtime-error");
      }
    }
    if (!m.active) {
      runtimeLine(node, "꺼져 있어 에너지가 쌓이지 않습니다.", "runtime-empty");
    }
  }

  function fillBuffRuntime(node, b) {
    if (b.pending) {
      runtimeLine(node, "버프 상태 계산 중…", "runtime-pending");
      return;
    }
    switch (b.kind) {
      case "ironWard": {
        const stored = Number(b.stored) || 0;
        const maxStored = Number(b.maxStored) || 0;
        runtimeLine(node, `저장한 물리 피해 ${stored} / ${maxStored} · 방출 ${b.releases ?? 0}회`);
        runtimeTrack(node, stored, maxStored, "runtime-fill-ward");
        // P3-7: 예약 버프이면서 파워 — 켜 둔 동안 저장하고 포효 키로 방출한다.
        if (!b.active) {
          runtimeLine(node, "꺼져 있어 막은 피해를 저장하지 않습니다. 켜고 포효 키(파워)로 방출합니다.", "runtime-empty");
        } else if (stored <= 0) {
          runtimeLine(node, "저장한 피해가 없어 아직 방출할 수 없습니다. 막은 물리 피해가 쌓이면 포효 키로 방출합니다.", "runtime-empty");
        } else {
          runtimeLine(node, "포효 키(파워)로 저장한 피해를 방출할 수 있습니다.");
        }
        break;
      }
      case "arcticArmour": {
        const stages = Number(b.stages) || 0;
        const maxStages = Number(b.maxStages) || 0;
        runtimeLine(node, `단계 ${stages} / ${maxStages} · 근접 반격 폭발 ${b.bursts ?? 0}회`);
        runtimeTrack(node, stages, maxStages, "runtime-fill-frost");
        if (!b.active) {
          runtimeLine(node, "꺼져 있어 단계가 쌓이지 않습니다.", "runtime-empty");
        }
        break;
      }
      case "timeOfNeed":
        if (b.active) {
          runtimeLine(node, `다음 회복까지 ${b.nextRecoverySec ?? 0}초 · 회복 ${b.recoveries ?? 0}회`);
        } else {
          runtimeLine(node, `꺼져 있어 회복하지 않습니다 · 회복 ${b.recoveries ?? 0}회`, "runtime-empty");
        }
        break;
      default:
        runtimeLine(node, "이 레벨의 버프 수치를 읽지 못해 효과가 없습니다.", "runtime-error");
        break;
    }
  }

  function fillSlotRuntime(node, slot) {
    node.textContent = "";
    if (slot.meta) {
      fillMetaRuntime(node, slot);
    } else if (slot.buff) {
      fillBuffRuntime(node, slot.buff);
    }
  }

  function renderSlots(data) {
    slotsList.textContent = "";
    if (skillsSpiritBadge && data && data.stats) {
      skillsSpiritBadge.textContent = `정신력 ${data.stats.spiritReserved ?? 0} / ${data.stats.spiritMax ?? 100}`;
    }
    const slots = data.slots || [];
    const attackSlots = slots.filter(s => s.occupied && s.gem && isAttackKind(s.gem.kind));
    // 결정 269·270: 세대 1은 모든 칸 젬이 소켓을 갖고, 메타 젬은 주문과 보조를 한 묶음으로 담는다.
    const gen1 = (data.gemGeneration ?? 0) >= 1;

    for (const slot of slots) {
      const card = el("div", "slot-card");
      if (selectedTarget && selectedTarget.slot === slot.slotIndex && selectedTarget.spellIdx < 0) {
        card.classList.add("selected");
      }

      const top = el("div", "slot-top");
      top.appendChild(el("span", "slot-num", `칸 ${slot.slotIndex + 1}`));

      if (!slot.occupied || !slot.gem) {
        top.appendChild(el("span", "section-sub", "(비어 있음)"));
        const actions = el("div", "slot-actions");
        const btnSelect = el("button", "btn btn-primary", "+ 스킬 장착");
        btnSelect.type = "button";
        btnSelect.onclick = () => {
          selectedTarget = { mode: "equip", slot: slot.slotIndex, spellIdx: -1, label: `칸 ${slot.slotIndex + 1} 스킬 장착` };
          if (gen1 && (data.nativeSpells || []).length > 0 && pickerSource !== "nativeSpells") {
            pickerSource = "nativeSpells";
          }
          updateTargetIndicator();
          renderSlots(data);
          renderInventory(data);
        };
        actions.appendChild(btnSelect);
        top.appendChild(actions);
        card.appendChild(top);
        slotsList.appendChild(card);
        continue;
      }

      const gem = slot.gem;
      const isNativeSpell = gem.kind === "nativeSpell";
      const kb = kindBadge(gem.kind);
      top.appendChild(el("span", `badge ${kb.cls}`, kb.text));
      top.appendChild(el("span", "gem-name", isNativeSpell ? gem.name : `${gem.name} Lv.${gem.level}`));
      if (isNativeSpell && Array.isArray(gem.tags)) {
        for (const t of gem.tags.slice(0, 4)) {
          top.appendChild(el("span", "native-tag", t));
        }
      }
      displayGemReason(top, gem);
      const hasSockets = gen1 ? gem.socketCount > 0 : (gem.kind !== "aura" && gem.kind !== "herald");
      if (hasSockets) {
        top.appendChild(el("span", "section-sub", `소켓 ${(gem.socketedGems || []).length}/${gem.socketCount}`));
      }
      // 켜기 버튼: 서버가 켜기 판정과 같은 기준으로 준 값(세대 1 HasReservation, 세대 0 오라·전령, 결정 272).
      const reservable = slot.reservable === undefined
        ? (gem.kind === "aura" || gem.kind === "herald")
        : Boolean(slot.reservable);

      // P3-7: 대리 파워(포효 키)를 쓰는 칸. 서버가 대리 파워 동기화와 같은 기준으로 준다(철의 수호는 켜기와 함께).
      const powerSlot = slot.powerSlot === undefined ? gem.kind === "guard" : Boolean(slot.powerSlot);
      const isGen1Meta = gen1 && gem.kind === "trigger";

      const actions = el("div", "slot-actions");
      if (reservable) {
        const isOn = Boolean(slot.auraActive);
        const isRequested = Boolean(slot.auraRequested);
        const sCost = (slot.computed && slot.computed.spiritCost) ? slot.computed.spiritCost : 0;
        let auraCls = "btn btn-primary";
        let auraLabel = `활성 OFF (-${sCost})`;
        if (isOn) {
          auraCls = "btn btn-aura-on";
          auraLabel = `활성 ON (-${sCost})`;
        } else if (isRequested) {
          auraCls = "btn btn-danger";
          const reqUnmet = gen1 && data.enforceGemRequirements !== false &&
            Boolean(slot.computed && slot.computed.requirementMet === false);
          auraLabel = reqUnmet
            ? `요구치 미달 · 대기 해제 (-${sCost})`
            : `정신력 부족 · 대기 해제 (-${sCost})`;
        }
        const btnAura = el("button", auraCls, auraLabel);
        btnAura.type = "button";
        btnAura.onclick = () => {
          sendCommand({ op: "toggleAura", reqId: window.poeNextReqId(), slot: slot.slotIndex });
        };
        actions.appendChild(btnAura);
      } else if (isNativeSpell) {
        actions.appendChild(el("span", "badge badge-native-spell", "원본 주문 연동"));
      } else if (gem.kind === "spell") {
        actions.appendChild(el("span", "badge badge-spell", `주문 칸 ${slot.slotIndex + 1}`));
      }
      if (powerSlot) {
        const powerBadge = el("span", "badge badge-guard", `파워 칸 ${slot.slotIndex + 1}`);
        if (reservable) {
          powerBadge.title = "켜 두면 막은 물리 피해를 저장하고, 포효 키(파워)로 저장한 피해를 방출합니다.";
        }
        actions.appendChild(powerBadge);
      }

      if (hasSockets && (gem.socketedGems || []).length < gem.socketCount) {
        const subLabel = gem.kind === "trigger" ? (gen1 ? "+ 주문·보조 담기" : "+ 주문 담기") : "+ 보조 장착";
        const btnAddSub = el("button", "btn btn-primary", subLabel);
        btnAddSub.type = "button";
        btnAddSub.onclick = () => {
          selectedTarget = {
            mode: "socket",
            slot: slot.slotIndex,
            spellIdx: -1,
            meta: isGen1Meta,
            label: `칸 ${slot.slotIndex + 1} ${gem.name} ${gem.kind === "trigger" ? (gen1 ? "주문·보조 소켓" : "주문 소켓") : "보조 소켓"}`
          };
          // 결정 299: 세대 1 메타 젬에는 스카이림 원본 주문을 담으므로 [내 스카이림 마법]부터 보인다.
          pickerSource = isGen1Meta && (data.nativeSpells || []).length > 0 ? "nativeSpells" : "gems";
          updateTargetIndicator();
          renderSlots(data);
          renderInventory(data);
        };
        actions.appendChild(btnAddSub);
      }

      const btnUnequip = el("button", "btn btn-danger", "해제");
      btnUnequip.type = "button";
      btnUnequip.onclick = () => {
        selectedTarget = null;
        updateTargetIndicator();
        sendCommand({ op: "unequip", reqId: window.poeNextReqId(), slot: slot.slotIndex });
      };
      actions.appendChild(btnUnequip);
      top.appendChild(actions);
      card.appendChild(top);

      if (isNativeSpell && slot.nativeComputed) {
        const nc = slot.nativeComputed;
        const parts = [
          `원본 피해 ×${nc.damageMult}`,
          nc.cannotCrit ? "치명타 불가" : `치명타 ${nc.critPct}%`,
          `마나 ×${nc.manaCostMult}`
        ];
        if ((nc.areaDamageMult ?? 1) > 1.005) parts.push(`범위 피해 ×${nc.areaDamageMult}`);
        if (Math.abs((nc.castSpeedMult ?? 1) - 1) > 0.005) parts.push(`시전 ×${nc.castSpeedMult}`);
        if ((nc.penetrationPct ?? 0) > 0) parts.push(`저항 관통 ${nc.penetrationPct}%`);
        // 결정 297: 갈래 투사체·관통한 뒤·촉발 반복은 그 투사체에만 붙는 적중 배율을 함께 보인다.
        const hitMult = (m) => (Math.abs((m ?? 1) - 1) > 0.005 ? ` ×${m}` : "");
        const extras = [];
        if ((nc.additionalProjectiles ?? 0) > 0) extras.push(`투사체 +${nc.additionalProjectiles}`);
        if ((nc.pierceCount ?? 0) > 0 || (nc.pierceChancePct ?? 0) > 0) {
          const pierceText = (nc.pierceCount ?? 0) > 0 ? `관통 +${nc.pierceCount}` : `관통 확률 ${nc.pierceChancePct}%`;
          extras.push(`${pierceText}(관통 뒤${hitMult(nc.piercedEnemyDamageMult)})`);
        }
        if (nc.forkEnabled) extras.push(`갈래(갈래 투사체${hitMult(nc.forkedDamageMult)})`);
        if ((nc.chainCount ?? 0) > 0) extras.push(`연쇄 +${nc.chainCount}`);
        if ((nc.echoCascades ?? 0) > 0) extras.push(`메아리 +${nc.echoCascades}`);
        if ((nc.maxSeals ?? 0) > 0) extras.push(`촉발 봉인 ${nc.maxSeals}(반복${hitMult(nc.repeatDamageMult)})`);
        if (extras.length > 0) parts.push(extras.join("/"));
        card.appendChild(el("div", "slot-stats-line", parts.join(" · ")));
        if (nc.areaSizeIgnored) {
          card.appendChild(el("div", "slot-stats-line slot-native-note",
            "범위 크기 보조(범위 확대·범위 집중의 범위·메아리 범위)는 스카이림 원본 주문에 적용되지 않습니다."));
        }
      } else if (slot.computed) {
        const c = slot.computed;
        let line = "";
        if (reservable) {
          line = `정신력 예약 ${c.spiritCost ?? 0} · 상태 ${slot.auraActive ? "활성 중" : "꺼짐"}`;
        } else {
          line = `평균 PoE 피해 ${c.avgDamage} · 치명타 ${c.critPct}% · ${formatSkillCost(c, data.stats?.bloodMagic)} · 반경 ×${c.areaMult}`;
          if (gem.kind === "guard") line += ` · 쿨다운 ${c.cooldownSec}초`;
          const extras = [];
          if ((c.projectileCount ?? 1) > 1) extras.push(`투사체 ${c.projectileCount}`);
          if ((c.pierceCount ?? 0) > 0) extras.push(`관통 +${c.pierceCount}`);
          if (c.forkEnabled) extras.push("분기");
          if ((c.chainCount ?? 0) > 0) extras.push(`연쇄 +${c.chainCount}`);
          if ((c.spellRepeatCount ?? 0) > 0) extras.push(`반복 +${c.spellRepeatCount}`);
          if (extras.length > 0) line += ` · ${extras.join("/")}`;
        }
        if (gen1 && c.requirementMet === false) {
          line += data.enforceGemRequirements === false ? " · 요구치 미달" : " · 요구치 미달(쓸 수 없음)";
        }
        card.appendChild(el("div", "slot-stats-line", line));
      }

      // P4b-3: 메타 에너지·버프 상태. 스킬 탭이 열린 동안 poeUpdateSkillRuntime이 이 줄만 다시 채운다.
      if (slot.meta || slot.buff) {
        const rt = el("div", "slot-runtime");
        rt.dataset.runtimeSlot = String(slot.slotIndex);
        fillSlotRuntime(rt, slot);
        card.appendChild(rt);
      }

      // 세대 1 메타 젬은 공격 칸에 연결하지 않는다(결정 269).
      if (gem.kind === "trigger" && !gen1) {
        const linkRow = el("div", "link-row");
        linkRow.appendChild(el("span", "", "연결 공격 칸:"));
        const sel = document.createElement("select");
        sel.className = "link-select";
        const optNone = document.createElement("option");
        optNone.value = "-1";
        optNone.textContent = "(연결 안 함)";
        sel.appendChild(optNone);
        for (const atk of attackSlots) {
          const opt = document.createElement("option");
          opt.value = String(atk.slotIndex);
          opt.textContent = `칸 ${atk.slotIndex + 1} — ${atk.gem.name} Lv.${atk.gem.level}`;
          sel.appendChild(opt);
        }
        sel.value = String(slot.linkedAttackSlot);
        sel.onchange = () => {
          sendCommand({ op: "link", reqId: window.poeNextReqId(), slot: slot.slotIndex, attackSlot: parseInt(sel.value, 10) });
        };
        linkRow.appendChild(sel);
        card.appendChild(linkRow);
      }

      const children = gem.socketedGems || [];
      if (children.length > 0) {
        const box = el("div", "sockets-box");
        children.forEach((child, idx) => {
          if (gem.kind === "trigger" && !gen1) {
            const spCard = el("div", "nested-spell-card");
            if (selectedTarget && selectedTarget.slot === slot.slotIndex && selectedTarget.spellIdx === idx) {
              spCard.classList.add("selected");
            }
            const spTop = el("div", "slot-top");
            const ckb = kindBadge(child.kind);
            spTop.appendChild(el("span", `badge ${ckb.cls}`, ckb.text));
            spTop.appendChild(el("span", "gem-name", `${child.name} Lv.${child.level}`));
            displayGemReason(spTop, child);
            spTop.appendChild(el("span", "section-sub", `보조 ${(child.socketedGems || []).length}/${child.socketCount}`));

            const spAct = el("div", "slot-actions");
            if ((child.socketedGems || []).length < child.socketCount) {
              const btnSpSup = el("button", "btn btn-primary", "+ 보조");
              btnSpSup.type = "button";
              btnSpSup.onclick = () => {
                selectedTarget = {
                  mode: "socket",
                  slot: slot.slotIndex,
                  spellIdx: idx,
                  label: `칸 ${slot.slotIndex + 1} > ${child.name} 보조 소켓`
                };
                updateTargetIndicator();
                renderSlots(data);
              };
              spAct.appendChild(btnSpSup);
            }
            const btnRemSp = el("button", "btn btn-danger", "빼기");
            btnRemSp.type = "button";
            btnRemSp.onclick = () => {
              if (selectedTarget && selectedTarget.slot === slot.slotIndex) {
                selectedTarget = null;
                updateTargetIndicator();
              }
              sendCommand({ op: "unsocket", reqId: window.poeNextReqId(), slot: slot.slotIndex, spellIdx: -1, socketIdx: idx });
            };
            spAct.appendChild(btnRemSp);
            spTop.appendChild(spAct);
            spCard.appendChild(spTop);

            if (child.computed) {
              const cc = child.computed;
              spCard.appendChild(el("div", "slot-stats-line",
                `평균 PoE 피해 ${cc.avgDamage} · 치명타 ${cc.critPct}% · ${formatSkillCost(cc, data.stats?.bloodMagic)} · 반경 ×${cc.areaMult} · 쿨다운 ${cc.cooldownSec}초`));
            }

            const nestedSups = child.socketedGems || [];
            if (nestedSups.length > 0) {
              const nbox = el("div", "sockets-box");
              nestedSups.forEach((sup, sIdx) => {
                const sRow = el("div", "socket-row");
                const skb = kindBadge(sup.kind);
                sRow.appendChild(el("span", `badge ${skb.cls}`, skb.text));
                sRow.appendChild(el("span", "", `${sup.name} Lv.${sup.level}`));
                displayGemReason(sRow, sup);
                const sAct = el("div", "slot-actions");
                const btnRemSup = el("button", "btn btn-danger", "빼기");
                btnRemSup.type = "button";
                btnRemSup.onclick = () => {
                  if (selectedTarget && selectedTarget.slot === slot.slotIndex) {
                    selectedTarget = null;
                    updateTargetIndicator();
                  }
                  sendCommand({ op: "unsocket", reqId: window.poeNextReqId(), slot: slot.slotIndex, spellIdx: idx, socketIdx: sIdx });
                };
                sAct.appendChild(btnRemSup);
                sRow.appendChild(sAct);
                nbox.appendChild(sRow);
              });
              spCard.appendChild(nbox);
            }
            box.appendChild(spCard);
          } else if (child.kind === "nativeSpell") {
            // P4b-3(결정 299): 메타 젬에 담긴 스카이림 원본 주문. 실물이 없어 해제해도 돌려받는 것이 없다(F0).
            const row = el("div", "socket-row socket-row-native");
            row.appendChild(el("span", "badge badge-native-spell", "내 마법"));
            row.appendChild(el("span", "gem-name", child.name));
            if (Array.isArray(child.tags)) {
              for (const t of child.tags.slice(0, 3)) {
                row.appendChild(el("span", "native-tag", t));
              }
            }
            const status = el("span", "section-sub meta-child-status");
            status.dataset.runtimeChild = `${slot.slotIndex}:${idx}`;
            fillMetaChildStatus(status, slot, child, idx);
            row.appendChild(status);
            const rAct = el("div", "slot-actions");
            const btnUnbind = el("button", "btn btn-danger", "연결 해제");
            btnUnbind.type = "button";
            btnUnbind.title = "원본 주문 연결만 풉니다. 돌려받는 젬은 없고, 언제든 다시 연결할 수 있습니다.";
            btnUnbind.onclick = () => {
              if (selectedTarget && selectedTarget.slot === slot.slotIndex) {
                selectedTarget = null;
                updateTargetIndicator();
              }
              sendCommand({ op: "unsocket", reqId: window.poeNextReqId(), slot: slot.slotIndex, spellIdx: -1, socketIdx: idx });
            };
            rAct.appendChild(btnUnbind);
            row.appendChild(rAct);
            box.appendChild(row);
          } else {
            const row = el("div", "socket-row");
            const ckb = kindBadge(child.kind);
            row.appendChild(el("span", `badge ${ckb.cls}`, ckb.text));
            row.appendChild(el("span", "", `${child.name} Lv.${child.level}`));
            displayGemReason(row, child);
            // 결정 269: 메타 젬 안의 보조가 메타 젬과 담긴 주문 어디에도 맞지 않으면 남아 있되 효과가 없다.
            if (child.hasTarget === false) {
              row.style.opacity = "0.6";
              row.appendChild(el("span", "section-sub", child.statusReason || "적용 대상 없음"));
            }
            if (gen1 && gem.kind === "trigger" && child.computed) {
              const cc = child.computed;
              row.appendChild(el("span", "section-sub",
                `피해 ${cc.avgDamage} · 치명타 ${cc.critPct}%${cc.requirementMet === false ? " · 요구치 미달" : ""}`));
            }
            const rAct = el("div", "slot-actions");
            const btnRem = el("button", "btn btn-danger", "빼기");
            btnRem.type = "button";
            btnRem.onclick = () => {
              if (selectedTarget && selectedTarget.slot === slot.slotIndex) {
                selectedTarget = null;
                updateTargetIndicator();
              }
              sendCommand({ op: "unsocket", reqId: window.poeNextReqId(), slot: slot.slotIndex, spellIdx: -1, socketIdx: idx });
            };
            rAct.appendChild(btnRem);
            row.appendChild(rAct);
            box.appendChild(row);
          }
        });
        card.appendChild(box);
      }

      slotsList.appendChild(card);
    }
  }

  function renderInventory(data) {
    inventoryList.textContent = "";
    const gen1 = (data.gemGeneration ?? 0) >= 1;
    const items = data.inventory || [];
    const nativeSpells = gen1 ? (data.nativeSpells || []) : [];

    if (!gen1 && pickerSource !== "gems") {
      pickerSource = "gems";
    }

    if (gen1) {
      const tabs = el("div", "picker-tabs");
      const btnGems = el("button", `picker-tab${pickerSource === "gems" ? " active" : ""}`, `보유 젬 (${items.length})`);
      btnGems.type = "button";
      btnGems.onclick = () => {
        pickerSource = "gems";
        renderInventory(data);
      };
      tabs.appendChild(btnGems);

      const btnNative = el("button", `picker-tab${pickerSource === "nativeSpells" ? " active" : ""}`, `내 스카이림 마법 (${nativeSpells.length})`);
      btnNative.type = "button";
      btnNative.onclick = () => {
        pickerSource = "nativeSpells";
        renderInventory(data);
      };
      tabs.appendChild(btnNative);
      inventoryList.appendChild(tabs);
    }

    if (gen1 && pickerSource === "nativeSpells") {
      const filters = el("div", "picker-tabs");
      const filterDefs = [
        { key: "all", label: "전체" },
        { key: "projectile", label: "투사체" },
        { key: "area", label: "범위" }
      ];
      for (const f of filterDefs) {
        const fb = el("button", `picker-tab${nativeSpellFilter === f.key ? " active" : ""}`, f.label);
        fb.type = "button";
        fb.onclick = () => {
          nativeSpellFilter = f.key;
          renderInventory(data);
        };
        filters.appendChild(fb);
      }
      inventoryList.appendChild(filters);

      // P4b-3(결정 299·301·305): 메타 젬 소켓을 고른 상태면 주문마다 그 메타 칸에 담을 수 있는지(서버 판정)를 보인다.
      const metaTarget = selectedTarget && selectedTarget.mode === "socket" && selectedTarget.meta
        ? selectedTarget.slot : null;
      if (metaTarget !== null) {
        inventoryList.appendChild(el("div", "section-sub picker-note",
          `칸 ${metaTarget + 1} 메타 젬에 담을 주문을 고르세요. 집중 주문과 확인 전 전달 방식(지면 대상·대상 지정·접촉·망토)은 담을 수 없습니다.`));
      }
      const metaCheckFor = (sp) => (Array.isArray(sp.metaChecks) ? sp.metaChecks.find(c => c.slot === metaTarget) : null)
        || { ok: false, reason: "이 메타 칸의 판정을 받지 못했습니다. 패널을 다시 열어 주세요." };

      const filtered = nativeSpells.filter(sp => {
        if (nativeSpellFilter === "projectile") return Boolean(sp.isProjectile);
        if (nativeSpellFilter === "area") return Boolean(sp.isArea);
        return true;
      });
      if (filtered.length === 0) {
        inventoryList.appendChild(el("div", "section-sub",
          nativeSpells.length === 0 ? "익힌 스카이림 마법이 없습니다." : "표시할 스카이림 마법이 없습니다."));
        return;
      }
      // 메타 칸 대상이면 담을 수 있는 주문을 위로(같은 묶음 안은 기존 순서).
      const ordered = metaTarget === null ? filtered
        : [...filtered.filter(sp => metaCheckFor(sp).ok), ...filtered.filter(sp => !metaCheckFor(sp).ok)];

      for (const sp of ordered) {
        const btn = document.createElement("button");
        btn.type = "button";
        btn.className = "inv-item";
        btn.appendChild(el("span", "badge badge-native-spell", "내 마법"));
        btn.appendChild(el("span", "gem-name", sp.name));
        if (Array.isArray(sp.tags)) {
          for (const t of sp.tags.slice(0, 3)) {
            btn.appendChild(el("span", "native-tag", t));
          }
        }

        if (metaTarget !== null) {
          const check = metaCheckFor(sp);
          const metaSlots = Array.isArray(sp.metaSlots) ? sp.metaSlots : [];
          // 결정 301: 같은 주문을 여러 곳에 연결할 수 있으므로 이미 연결된 곳은 안내만 한다.
          const linked = [];
          if (sp.boundSlot >= 0) linked.push(`칸 ${sp.boundSlot + 1}`);
          if (metaSlots.length > 0) linked.push(`메타 ${metaSlots.map(m => m + 1).join("·")}`);
          btn.appendChild(el("span", "inv-right", linked.length > 0 ? `연결: ${linked.join(", ")}` : (sp.school || "주문")));
          if (!check.ok) {
            btn.disabled = true;
            btn.classList.add("pick-disabled");
            btn.appendChild(el("span", "section-sub pick-reason", check.reason || "이 메타 젬에 담을 수 없습니다."));
          } else {
            btn.onclick = () => {
              sendCommand({
                op: "bindNativeSpellInMeta",
                reqId: window.poeNextReqId(),
                slot: metaTarget,
                bindingId: sp.bindingId
              });
            };
          }
          inventoryList.appendChild(btn);
          continue;
        }

        if (sp.boundSlot >= 0) {
          btn.style.opacity = "0.7";
        }
        const rightText = sp.boundSlot >= 0 ? `칸 ${sp.boundSlot + 1} 연결됨` : (sp.school || "주문");
        btn.appendChild(el("span", "inv-right", rightText));

        btn.onclick = () => {
          if (!selectedTarget || selectedTarget.mode !== "equip") {
            showToast(false, selectedTarget
              ? "이 소켓에는 스카이림 마법을 담을 수 없습니다. 빈 칸의 [+ 스킬 장착] 또는 메타 젬의 [+ 주문·보조 담기]를 고르세요."
              : "먼저 왼쪽 빈 스킬 칸에서 [+ 스킬 장착]을 선택하세요.");
            return;
          }
          sendCommand({
            op: "bindNativeSpell",
            reqId: window.poeNextReqId(),
            slot: selectedTarget.slot,
            bindingId: sp.bindingId
          });
        };
        inventoryList.appendChild(btn);
      }
      return;
    }

    if (items.length === 0) {
      inventoryList.appendChild(el("div", "section-sub", "인벤토리에 보관 중인 젬이 없습니다."));
      return;
    }

    for (const item of items) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "inv-item";

      const kb = kindBadge(item.kind);
      btn.appendChild(el("span", `badge ${kb.cls}`, kb.text));
      if (item.tracked) {
        btn.appendChild(el("span", "badge badge-tracked", "보관"));
      }
      btn.appendChild(el("span", "gem-name", item.name));
      displayGemReason(btn, item);
      const detail = item.tracked
        ? (item.socketCount > 0
            ? `Lv.${item.level} · 소켓 ${item.socketedCount}/${item.socketCount}`
            : `Lv.${item.level}`)
        : `순정 ×${item.count}`;
      btn.appendChild(el("span", "inv-right", detail));

      // 결정 269·299: 세대 1 메타 젬 소켓에는 보조 젬만 넣는다(수제 PoE 주문·메타 안 메타 거절, 사유는 서버가 준다).
      if (selectedTarget && selectedTarget.mode === "socket" && selectedTarget.meta && item.metaBlock) {
        btn.disabled = true;
        btn.classList.add("pick-disabled");
        btn.appendChild(el("span", "section-sub pick-reason", item.metaBlock));
        inventoryList.appendChild(btn);
        continue;
      }

      btn.onclick = () => {
        if (!selectedTarget) {
          showToast(false, "먼저 왼쪽 스킬 칸에서 장착할 대상을 선택하세요.");
          return;
        }
        if (selectedTarget.mode === "equip") {
          sendCommand({
            op: "equip",
            reqId: window.poeNextReqId(),
            slot: selectedTarget.slot,
            gemId: item.gemId,
            ownerFormId: item.ownerFormId || 0,
            uniqueId: item.uniqueId || 0
          });
        } else {
          sendCommand({
            op: "socket",
            reqId: window.poeNextReqId(),
            slot: selectedTarget.slot,
            spellIdx: selectedTarget.spellIdx,
            gemId: item.gemId,
            ownerFormId: item.ownerFormId || 0,
            uniqueId: item.uniqueId || 0
          });
        }
      };

      inventoryList.appendChild(btn);
    }
  }

  // 결정 268(계획 4.10): 가방의 미가공 젬을 고르면 새길 젬과 레벨을 올릴 대상을 보이고, 확인을 받은 뒤 보낸다.
  let selectedUncutId = null;
  let pendingUncutAction = null;

  function uncutOptionButton(option, onPick) {
    const btn = el("button", "inv-item");
    btn.type = "button";
    btn.appendChild(el("span", "gem-name", option.label));
    if (option.right) btn.appendChild(el("span", "inv-right", option.right));
    if (!option.ok) {
      btn.disabled = true;
      btn.classList.add("uncut-disabled");
      btn.appendChild(el("span", "section-sub", option.reason || "지금은 할 수 없습니다."));
    } else {
      btn.onclick = onPick;
    }
    return btn;
  }

  function renderUncutDetail(stack) {
    uncutDetail.textContent = "";
    if (!stack) return;

    if (pendingUncutAction && pendingUncutAction.uncut === stack.contentId) {
      const box = el("div", "uncut-confirm");
      box.appendChild(el("div", "", pendingUncutAction.text));
      const row = el("div", "slot-actions");
      const btnOk = el("button", "btn btn-primary", "확인");
      btnOk.type = "button";
      btnOk.onclick = () => {
        const payload = { ...pendingUncutAction.payload, reqId: window.poeNextReqId() };
        pendingUncutAction = null;
        renderUncutDetail(stack);
        sendCommand(payload);
      };
      const btnCancel = el("button", "btn", "취소");
      btnCancel.type = "button";
      btnCancel.onclick = () => {
        pendingUncutAction = null;
        renderUncutDetail(stack);
      };
      row.appendChild(btnOk);
      row.appendChild(btnCancel);
      box.appendChild(row);
      uncutDetail.appendChild(box);
      return;
    }

    const engrave = Array.isArray(stack.engrave) ? stack.engrave : [];
    uncutDetail.appendChild(el("div", "section-sub", "새기기 (새 젬 만들기)"));
    if (engrave.length === 0) {
      uncutDetail.appendChild(el("div", "section-sub", "이 미가공 젬으로 새길 수 있는 젬이 없습니다."));
    }
    for (const opt of engrave) {
      const levelText = stack.kind === "support" ? "" : ` (레벨 ${stack.level})`;
      uncutDetail.appendChild(uncutOptionButton(
        { label: `${opt.name}${levelText}`, right: `등급 ${opt.tier}`, ok: opt.ok, reason: opt.reason },
        () => {
          pendingUncutAction = {
            uncut: stack.contentId,
            key: `engrave:${opt.gemId}`,
            text: `${stack.name} 1개를 써서 ${opt.name}${levelText}을(를) 새깁니다.`,
            payload: { op: "uncutEngrave", uncut: stack.contentId, gemId: opt.gemId }
          };
          renderUncutDetail(stack);
        }));
    }

    if (stack.kind !== "support") {
      const targets = Array.isArray(stack.levelUp) ? stack.levelUp : [];
      uncutDetail.appendChild(el("div", "section-sub", `레벨 올리기 (${stack.level}레벨로)`));
      if (targets.length === 0) {
        uncutDetail.appendChild(el("div", "section-sub", "레벨을 올릴 수 있는 젬이 없습니다."));
      }
      for (const t of targets) {
        uncutDetail.appendChild(uncutOptionButton(
          { label: `${t.where} · ${t.name}`, right: `Lv.${t.level} → ${stack.level}`, ok: t.ok, reason: t.reason },
          () => {
            pendingUncutAction = {
              uncut: stack.contentId,
              key: `level:${JSON.stringify(t.target)}`,
              text: `${stack.name} 1개를 써서 ${t.where}의 ${t.name}을(를) ${t.level}레벨에서 ${stack.level}레벨로 올립니다.`,
              payload: { op: "uncutLevelUp", uncut: stack.contentId, ...t.target }
            };
            renderUncutDetail(stack);
          }));
      }
    }
  }

  // 확인 대기 중인 선택지가 새 패널 데이터에서도 그대로 가능한지(대상 젬 번호까지 같은지) 본다.
  function pendingStillValid(stack) {
    if (!pendingUncutAction || !stack) return false;
    if (pendingUncutAction.key.startsWith("engrave:")) {
      const gemId = pendingUncutAction.key.slice("engrave:".length);
      return (stack.engrave || []).some(o => o.ok && o.gemId === gemId);
    }
    return (stack.levelUp || []).some(t => t.ok && `level:${JSON.stringify(t.target)}` === pendingUncutAction.key);
  }

  function renderUncut(data) {
    if (!uncutBlock || !uncutList || !uncutDetail) return;
    const gen1 = (data.gemGeneration ?? 0) >= 1;
    uncutBlock.classList.toggle("hidden", !gen1);
    uncutList.textContent = "";
    if (!gen1) {
      selectedUncutId = null;
      pendingUncutAction = null;
      uncutDetail.textContent = "";
      return;
    }
    const stacks = Array.isArray(data.uncutGems) ? data.uncutGems : [];
    if (!stacks.some(s => s.contentId === selectedUncutId)) {
      selectedUncutId = null;
    }
    if (pendingUncutAction && (pendingUncutAction.uncut !== selectedUncutId ||
        !pendingStillValid(stacks.find(s => s.contentId === selectedUncutId)))) {
      pendingUncutAction = null;
    }
    if (stacks.length === 0) {
      uncutList.appendChild(el("div", "section-sub", "가방에 미가공 젬이 없습니다."));
    }
    for (const stack of stacks) {
      const btn = el("button", "inv-item");
      btn.type = "button";
      if (stack.contentId === selectedUncutId) btn.classList.add("selected");
      btn.appendChild(el("span", "gem-name", stack.name));
      btn.appendChild(el("span", "inv-right", `×${stack.count}`));
      btn.onclick = () => {
        selectedUncutId = selectedUncutId === stack.contentId ? null : stack.contentId;
        pendingUncutAction = null;
        renderUncut(data);
      };
      uncutList.appendChild(btn);
    }
    renderUncutDetail(stacks.find(s => s.contentId === selectedUncutId));
  }

  function renderStats(data) {
    statsGrid.textContent = "";
    const s = data.stats;
    if (!s) return;
    const rows = [
      ["힘 / 민첩 / 지능", `${s.str} / ${s.dex} / ${s.intel}`],
      ["PoE 생명력", s.poeMaxLife],
      ["PoE 마나", s.poeMaxMana],
      ["정신력 (예약/최대)", `${s.spiritReserved ?? 0} / ${s.spiritMax ?? 100}`],
      ["에너지 실드", `${s.esCurrent} / ${s.esMax}`],
      ["용암 방패 보호막", `${s.guardShield ?? 0} / ${s.guardMax ?? 0}`],
      ["방어도 / 회피", `${s.armour} / ${s.evasion}`],
      ["물리 / 원소 피해 감소", `${s.physDR}% / ${s.elemDR}%`],
      ["화염 / 냉기 저항", `${s.fireResist}% (${s.maxFireResist ?? 75}%) / ${s.coldResist}% (${s.maxColdResist ?? 75}%)`],
      ["번개 / 카오스 저항", `${s.lightningResist}% (${s.maxLightningResist ?? 75}%) / ${s.chaosResist}% (${s.maxChaosResist ?? 75}%)`]
    ];
    for (const [k, v] of rows) {
      const row = el("div", "stat-row");
      row.appendChild(el("span", "stat-k", k));
      row.appendChild(el("span", "stat-v", v));
      statsGrid.appendChild(row);
    }
  }

  function showToast(ok, message) {
    panelToast.textContent = message || "";
    panelToast.className = `panel-toast ${ok ? "ok" : "err"}`;
  }
  window.poeShowToast = showToast;

  btnClose.onclick = () => sendCommand({ op: "close" });

  // ---- C++ -> JS Interop 핸들러 ----
  // 결정 185: 적 ES 표시. visible=false면 숨긴다. rarity: 0 일반, 1 매직, 2 레어
  const enemyEsRoot = document.getElementById("enemy-es-root");
  const enemyEsName = document.getElementById("enemy-es-name");
  const enemyEsText = document.getElementById("enemy-es-text");
  const enemyEsFill = document.getElementById("enemy-es-fill");
  window.poeUpdateEnemyEs = (jsonStr) => {
    if (!enemyEsRoot) {
      return;
    }
    try {
      const e = JSON.parse(jsonStr);
      const max = Number(e.max || 0);
      if (!e.visible || !(max > 0)) {
        enemyEsRoot.classList.add("hidden");
        enemyEsRoot.setAttribute("aria-hidden", "true");
        return;
      }
      const cur = Math.min(max, Math.max(0, Number(e.current || 0)));
      const rarity = Number(e.rarity || 0);
      // 막대 폭은 반올림 전 실제 비율(천분율). 없으면 표시 수치로 계산한다.
      const permille = Number.isFinite(Number(e.fillPermille))
        ? Math.min(1000, Math.max(0, Number(e.fillPermille)))
        : (cur / max) * 1000;
      enemyEsName.textContent = String(e.name || "");
      enemyEsName.className = `enemy-es-name${rarity === 2 ? " rarity-rare" : rarity === 1 ? " rarity-magic" : ""}`;
      enemyEsText.textContent = `ES ${cur} / ${max}`;
      enemyEsFill.style.width = `${(permille / 10).toFixed(1)}%`;
      enemyEsRoot.classList.remove("hidden");
      enemyEsRoot.setAttribute("aria-hidden", "false");
    } catch (err) {
      enemyEsRoot.classList.add("hidden");
      enemyEsRoot.setAttribute("aria-hidden", "true");
      console.error("poeUpdateEnemyEs failed", err);
    }
  };

  window.poeUpdateHud = (jsonStr) => {
    try {
      const h = JSON.parse(jsonStr);
      updateUiScaleSettings(h);
      hudLevel.textContent = String(h.exileLevel || 1);
      const xp = Number(h.exileXp || 0);
      const req = Math.max(1, Number(h.exileReqXp || 1000));
      hudXpText.textContent = `${xp} / ${req}`;
      hudXpFill.style.width = `${Math.min(100, Math.max(0, (xp / req) * 100)).toFixed(1)}%`;

      const pts = Number(h.unallocatedPoints || 0);
      if (pts > 0) {
        hudPtsBadge.textContent = `+${pts}P`;
        hudPtsBadge.classList.remove("hidden");
      } else {
        hudPtsBadge.classList.add("hidden");
      }

      const esMax = Number(h.esMax || 0);
      const esCur = Number(h.esCurrent || 0);
      if (esMax > 0) {
        hudEsRow.classList.remove("hidden");
        hudEsText.textContent = `${esCur} / ${esMax}`;
        hudEsFill.style.width = `${Math.min(100, Math.max(0, (esCur / esMax) * 100)).toFixed(1)}%`;
      } else {
        hudEsRow.classList.add("hidden");
      }

      if (hudSpiritChip) {
        hudSpiritChip.textContent = `정신력 ${Number(h.spiritReserved || 0)} / ${Number(h.spiritMax || 100)}`;
      }
      if (hudGuardChip) {
        const gCur = Number(h.guardShield || 0);
        const gMax = Number(h.guardMax || 0);
        if (gMax > 0 && gCur > 0) {
          hudGuardChip.textContent = `용암 방패 ${gCur} / ${gMax}`;
          hudGuardChip.classList.remove("hidden");
        } else {
          hudGuardChip.classList.add("hidden");
        }
      }
      if (hudHhChip) {
        const hh = Number(h.hhStacks || 0);
        if (hh > 0) {
          hudHhChip.textContent = `헤드헌터 ×${hh}`;
          hudHhChip.classList.remove("hidden");
        } else {
          hudHhChip.classList.add("hidden");
        }
      }
      if (hudMapChip) {
        if (h.mapActive) {
          if (h.mapIsArena4) {
            const st = h.mapBossKilled
              ? (h.mapArena4Unlocked ? "결투장 정복" : "결투장 보스 처치 · 4차 미획득")
              : `4차 결투장 P${Number(h.mapArenaPhase || 1)}`;
            hudMapChip.textContent = `${st} · Lv.${Number(h.mapAreaLevel || 75)}`;
          } else {
            const st = h.mapBossKilled ? "보스 처치" : `포털 ${Number(h.mapPortalsRemaining || 0)}/${Number(h.mapPortalsTotal || 6)}`;
            hudMapChip.textContent = `지도 T${Number(h.mapTier || 1)} Lv.${Number(h.mapAreaLevel || 68)} · ${st}`;
          }
          hudMapChip.classList.remove("hidden");
        } else {
          hudMapChip.classList.add("hidden");
        }
      }
      if (hudCharmsRow) {
        const charms = Array.isArray(h.charms) ? h.charms : [];
        hudCharmsRow.textContent = "";
        if (charms.length > 0) {
          hudCharmsRow.classList.remove("hidden");
          for (const ch of charms) {
            const chip = el(
              "span",
              `hud-charm-chip${ch.active ? " active" : ""}`,
              ch.occupied ? `${ch.koName} ${ch.charges}/${ch.maxCharges}` : "참 비어있음"
            );
            hudCharmsRow.appendChild(chip);
          }
        } else {
          hudCharmsRow.classList.add("hidden");
        }
      }
    } catch (_) {
    }
  };

  window.poeUpdatePanel = (jsonStr) => {
    try {
      const data = JSON.parse(jsonStr);
      lastPanelData = data;
      updateUiScaleSettings(data);
      panelBuildWarning?.classList.toggle("hidden", data.uiBuildMismatch !== true);
      // C-31: 탭 전환 직후 앞서 보낸 명령의 응답이 방금 선택한 탭을 되돌리지 못하게 600ms 보호
      if (data.activeTab && (Date.now() - lastManualTabSwitchAt > 600 || data.activeTab === activeTab)) {
        applyActiveTab(data.activeTab);
      }
      revalidateSelectedTarget(data);
      const ptsDisp = Number(data.unallocatedPoints ?? 0);
      panelHeaderMeta.textContent =
        `유배자 Lv.${data.exileLevel} · ${data.className} · XP ${data.exileXp}/${data.exileReqXp} · 미배분 포인트 ${ptsDisp}`;
      updateTargetIndicator();
      renderSlots(data);
      renderInventory(data);
      renderUncut(data);
      renderStats(data);
      if (window.poeTreeModule && typeof window.poeTreeModule.updateState === "function") {
        window.poeTreeModule.updateState(data);
      }
      if (window.poeGearModule && typeof window.poeGearModule.updateState === "function") {
        window.poeGearModule.updateState(data);
      }
      if (window.poeMapsModule && typeof window.poeMapsModule.updateState === "function") {
        window.poeMapsModule.updateState(data);
      }
    } catch (err) {
      // C-31: 렌더/파싱 예외를 삼키지 않고 사용자에게 오류 토스트 노출
      showToast(false, `패널 갱신 오류: ${err && err.message ? err.message : "알 수 없는 오류"}`);
    }
  };

  // P4b-3 작업 순서 6: 스킬 탭이 열린 동안 게임이 바뀐 메타 에너지·버프 상태만 보낸다(0.25초 간격, 바뀔 때만).
  // 칸 카드 전체를 다시 그리지 않고 실행 상태 줄과 담긴 주문의 상태만 다시 채운다.
  window.poeUpdateSkillRuntime = (jsonStr) => {
    try {
      const data = JSON.parse(jsonStr);
      if (!lastPanelData || !Array.isArray(lastPanelData.slots) || !data || !Array.isArray(data.slots)) return;
      for (const upd of data.slots) {
        const slot = lastPanelData.slots[upd.slotIndex];
        if (!slot || !slot.occupied || !slot.gem) continue;
        if (upd.meta && slot.meta) slot.meta = upd.meta;
        if (upd.buff && slot.buff) slot.buff = upd.buff;
        const node = slotsList.querySelector(`[data-runtime-slot="${upd.slotIndex}"]`);
        if (node) fillSlotRuntime(node, slot);
        (slot.gem.socketedGems || []).forEach((child, idx) => {
          if (child.kind !== "nativeSpell") return;
          const childNode = slotsList.querySelector(`[data-runtime-child="${upd.slotIndex}:${idx}"]`);
          if (childNode) fillMetaChildStatus(childNode, slot, child, idx);
        });
      }
    } catch (err) {
      showToast(false, `스킬 상태 갱신 오류: ${err && err.message ? err.message : "알 수 없는 오류"}`);
    }
  };

  window.poeOnPanelOpen = (jsonStr) => {
    panelToast.classList.add("hidden");
    panelBackdrop.classList.remove("hidden");
    let tab = activeTab;
    if (jsonStr) {
      try {
        const parsed = JSON.parse(jsonStr);
        if (parsed && parsed.tab) {
          tab = parsed.tab;
        }
      } catch (_) {
      }
    }
    applyActiveTab(tab);
    if (lastPanelData) {
      renderSlots(lastPanelData);
    }
    if (!requestedBuildCheck && typeof window.poeCommand === "function") {
      requestedBuildCheck = true;
      sendCommand({ op: "refresh" });
    }
  };

  window.poeOnPanelClose = () => {
    selectedTarget = null;
    selectedUncutId = null;
    pendingUncutAction = null;
    lastPanelData = null;
    updateTargetIndicator();
    panelBackdrop.classList.add("hidden");
    if (window.poeTreeModule) {
      if (typeof window.poeTreeModule.onPanelClose === "function") {
        window.poeTreeModule.onPanelClose();
      } else if (typeof window.poeTreeModule.setActive === "function") {
        window.poeTreeModule.setActive(false);
      }
    }
    if (window.poeGearModule && typeof window.poeGearModule.onPanelClose === "function") {
      window.poeGearModule.onPanelClose();
    }
    if (window.poeMapsModule && typeof window.poeMapsModule.onPanelClose === "function") {
      window.poeMapsModule.onPanelClose();
    }
  };

  window.poeToast = (jsonStr) => {
    try {
      const t = JSON.parse(jsonStr);
      showToast(Boolean(t.ok), t.message || "");
    } catch (_) {
    }
  };

  window.poeImeText = (jsonStr) => {
    try {
      const msg = JSON.parse(jsonStr);
      if (window.poeTreeModule && typeof window.poeTreeModule.onImeText === "function") {
        window.poeTreeModule.onImeText(msg.text || "");
      }
    } catch (_) {
    }
  };

  window.poeImeKey = (jsonStr) => {
    try {
      const msg = JSON.parse(jsonStr);
      if (window.poeTreeModule && typeof window.poeTreeModule.onImeKey === "function") {
        window.poeTreeModule.onImeKey(msg.key || "");
      }
    } catch (_) {
    }
  };

  window.poeBlurSearch = () => {
    if (window.poeTreeModule && typeof window.poeTreeModule.blurSearch === "function") {
      window.poeTreeModule.blurSearch();
    }
  };

  applyUiScale();
})();
