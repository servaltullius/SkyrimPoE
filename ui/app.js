(() => {
  "use strict";

  const skillsSpiritBadge = document.getElementById("skills-spirit-badge");

  const panelBackdrop = document.getElementById("panel-backdrop");
  const pmClass = document.getElementById("pm-class");
  const pmLevel = document.getElementById("pm-level");
  const pmXp = document.getElementById("pm-xp");
  const pmXpFill = document.getElementById("pm-xp-fill");
  const pmPoints = document.getElementById("pm-points");
  const tabPanelLocked = document.getElementById("tab-panel-locked");
  const lockedTitle = document.getElementById("locked-title");
  const lockedText = document.getElementById("locked-text");
  const panelBuildWarning = document.getElementById("panel-build-warning");
  const panelToast = document.getElementById("panel-toast");
  const tabBtnSkills = document.getElementById("tab-btn-skills");
  const tabBtnTree = document.getElementById("tab-btn-tree");
  const tabBtnGear = document.getElementById("tab-btn-gear");
  const tabBtnMaps = document.getElementById("tab-btn-maps");
  const tabPanelSkills = document.getElementById("tab-panel-skills");
  const tabPanelTree = document.getElementById("tab-panel-tree");
  const tabPanelGear = document.getElementById("tab-panel-gear");
  // 화폐 제작이 열리기 전의 장비 탭(장착 장비 수치·봉인 토큰 감정). gear.js가 그린다.
  const tabPanelGear2 = document.getElementById("tab-panel-gear2");
  const tabPanelMaps = document.getElementById("tab-panel-maps");
  const targetIndicator = document.getElementById("target-indicator");
  const slotsList = document.getElementById("slots-list");
  const inventoryList = document.getElementById("inventory-list");
  const statsGrid = document.getElementById("stats-grid");
  const uncutBlock = document.getElementById("uncut-block");
  const uncutList = document.getElementById("uncut-list");
  const uncutDetail = document.getElementById("uncut-detail");
  const btnClose = document.getElementById("btn-close");
  // 결정 308: 세대 1 스킬 탭
  const tabPanelSkills2 = document.getElementById("tab-panel-skills2");
  const sk2Rows = document.getElementById("sk2-rows");
  const sk2Grants = document.getElementById("sk2-grants");
  const sk2GrantCount = document.getElementById("sk2-grant-count");
  const sk2GrantList = document.getElementById("sk2-grant-list");
  const sk2SideEl = document.getElementById("sk2-side");
  const sk2SpiritBar = document.getElementById("sk2-spirit-bar");
  const sk2SpiritText = document.getElementById("sk2-spirit-text");
  const sk2SpiritNote = document.getElementById("sk2-spirit-note");
  const panelShell = document.querySelector(".panel-shell");

  const UI_PROTOCOL_VERSION = 7;

  // 결정 283: 고해상도 UI 배율. 뷰가 게임 해상도로 만들어지고 CSS 픽셀이 화면 픽셀과 1:1이라,
  // 화면 세로 1080을 기준으로 키운다(1080 이하는 1배). 자동 배율과 배수는 설정 메뉴(결정 556)나 INI [UI]에서 바꾼다.
  // 레이아웃을 바꾸지 않도록 transform으로 키우고, 키운 뒤에도 화면 안에 들어가게 패널 크기를 배율로 나눈다.
  // 게임 중 표시와 화면 배치는 hud-pieces.js가 같은 규칙으로 키운다.
  const BASE_UI_HEIGHT = 1080;
  let uiScaleSettings = { auto: true, multiplier: 1 };
  let appliedUiKey = "";

  function computeUiScale() {
    const height = Number(window.innerHeight) || BASE_UI_HEIGHT;
    const auto = uiScaleSettings.auto ? Math.max(1, height / BASE_UI_HEIGHT) : 1;
    const raw = auto * uiScaleSettings.multiplier;
    return Math.min(4, Math.max(0.5, Math.round(raw * 100) / 100));
  }

  function applyUiScale() {
    const s = computeUiScale();
    // 배율을 적용한 뒤 실제로 쓸 수 있는 패널의 너비와 높이에 맞춘다.
    const width = window.innerWidth * 0.96 / s;
    const height = window.innerHeight * 0.93 / s;
    panelShell?.classList.toggle("sk-narrow", width < 1110);
    panelShell?.classList.toggle("sk-compact", height < 630);
    panelShell?.classList.toggle("sk-small", width < 900);
    panelShell?.classList.toggle("sk-short", height < 748);
    const key = `${s}`;
    if (key === appliedUiKey) return;
    appliedUiKey = key;
    const shell = document.querySelector(".panel-shell");
    // 모서리 장식이 창 밖에 걸쳐 있으므로 배율은 장식까지 감싼 틀에 준다(결정 310). 크기는 창에 준다.
    const frame = document.querySelector(".panel-frame") || shell;
    if (s === 1) {
      if (frame) {
        frame.style.transform = "";
        frame.style.transformOrigin = "";
        frame.style.flexShrink = "";
      }
      if (shell) { shell.style.width = ""; shell.style.height = ""; }
    } else {
      if (frame) {
        frame.style.transformOrigin = "center center";
        frame.style.transform = `scale(${s})`;
        // 배율이 1보다 작으면 레이아웃 폭이 화면보다 넓을 수 있다. flex가 먼저 줄이면 transform 뒤 크기가 의도보다 작아진다.
        frame.style.flexShrink = "0";
      }
      if (shell) {
        shell.style.width = `min(1460px, ${(96 / s).toFixed(3)}vw)`;
        shell.style.height = `min(880px, ${(93 / s).toFixed(3)}vh)`;
      }
    }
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
  // 결정 311: 게임에서는 Magelight의 window.magelight.send로 DLL에 보낸다. 미리보기는 가짜 window.poeCommand를 둔다.
  function hostBridgeAvailable() {
    return Boolean(window.magelight && typeof window.magelight.send === "function") ||
      typeof window.poeCommand === "function";
  }

  window.poeSendCommand = (payload) => {
    const text = JSON.stringify({ ...payload, buildId: uiBuildId, uiProtocol: UI_PROTOCOL_VERSION });
    if (window.magelight && typeof window.magelight.send === "function") {
      window.magelight.send("poeCommand", text);
    } else if (typeof window.poeCommand === "function") {
      window.poeCommand(text);
    }
  };

  let activeTab = "skills";
  let lastPanelData = null;
  let requestedBuildCheck = false;
  let lastManualTabSwitchAt = 0;
  let selectedTarget = null; // { mode: "equip"|"socket", slot: number, spellIdx: number, label: string }
  let pickerSource = "gems"; // "gems" | "nativeSpells"
  let nativeSpellFilter = "all"; // "all" | "projectile" | "area"
  // 세대 1 오른쪽 열은 detail(선택 칸) · grant(전직 스킬) · picker(후보) · bag(가방) · uncut(미가공 젬).
  let skillsGen1 = false;
  let sk2Selected = null;
  let sk2GrantId = null;
  let sk2Mode = "detail";
  let sk2Picker = null; // { kind: "equip"|"socket", slot, meta, label, source }
  let sk2Hover = null; // 정신력 미리보기 { slot, cost }
  let sk2SlotError = null; // { slot, message }
  // 마지막으로 보낸 칸 명령 { slot, op, reqId }. 응답의 op·reqId가 같을 때만 그 칸에 결과를 붙인다.
  let lastCommandSlot = null;
  let bowSelection = null;
  let pendingBow = null;
  let bowView = null;
  let toastTimer = 0;
  let lastLockSignature = "";

  function sendCommand(payload) {
    window.poeSendCommand(payload);
  }

  // 결정 308 U6: 아직 열리지 않은 탭은 잠금 표시를 달고, 누르거나 단축키로 오면 안내 한 장을 보인다.
  // 안전 제거 정리는 설정 메뉴로 옮겼으므로(U7) 지도 장치 탭도 잠글 수 있다.
  const LOCKED_TABS = {
    maps: {
      // 세대 1은 새 지도 입장을 끈다(결정 239·248). 예전 세이브에 진행 중인 지도가 있으면 귀환·포기·탈출을 써야 하므로 잠그지 않는다.
      isLocked: (data) => {
        if (!data || !data.contentFeatures || data.contentFeatures.mapEntry !== false) return false;
        const maps = data.maps || {};
        const active = Boolean(maps.active && maps.active.active);
        return !active && !maps.travelInProgress && !maps.unauthorizedInPackCell && !maps.inPackCell;
      },
      title: "지도 장치는 아직 열리지 않았습니다",
      text: "지도 입장과 아틀라스는 다음 업데이트에서 열립니다. 지금은 스킬 젬과 패시브 트리로 빌드를 만들 수 있습니다.",
    },
    gear: {
      // 감정·장비 수치·제작 중 하나라도 켜져 있거나 장비 자료(gen1Gear)가 오면 연다. 셋 다 꺼진 패키지만 잠근다.
      isLocked: (data) => {
        if (!data || !data.contentFeatures || data.gen1Gear) return false;
        const f = data.contentFeatures;
        return f.crafting === false && f.identification === false && f.equipmentStats === false;
      },
      title: "장비·제작은 아직 열리지 않았습니다",
      text: "아이템 드롭과 제작은 다음 업데이트에서 열립니다. 지금은 스킬 젬과 패시브 트리로 빌드를 만들 수 있습니다.",
    },
  };

  // 마지막으로 받은 잠금 판단 자료. 패널을 닫으면 lastPanelData를 비우므로, 다시 열 때 첫 갱신 전에도 잠금이 풀려 보이지
  // 않게 따로 둔다(게임 세션 동안 contentFeatures는 바뀌지 않음).
  let lastLockSource = null;

  function isTabLocked(tab) {
    const entry = LOCKED_TABS[tab];
    return Boolean(entry && entry.isLocked(lastPanelData || lastLockSource));
  }

  // 장비 탭이 화폐 제작 전 화면(장착 장비·감정)을 쓰는지. 판단은 gear.js가 한다(그리기와 같은 기준).
  function gearUsesGen1View() {
    const m = window.poeGearModule;
    return Boolean(m && typeof m.isGen1View === "function" && m.isGen1View(lastPanelData || lastLockSource));
  }

  function renderHeaderMeta(data) {
    const xp = Math.max(0, Number(data.exileXp ?? 0));
    const reqXp = Math.max(0, Number(data.exileReqXp ?? 0));
    const points = Math.max(0, Number(data.unallocatedPoints ?? 0));
    pmClass.textContent = data.className || "미선택";
    pmLevel.textContent = `Lv.${data.exileLevel ?? 1}`;
    // 게임은 필요 경험치를 늘 1 이상 보낸다. 0이면 아직 자료가 없는 것으로 보고 비워 둔다.
    pmXp.textContent = reqXp > 0 ? `${xp} / ${reqXp}` : "-";
    pmXpFill.style.width = `${reqXp > 0 ? Math.min(100, (xp / reqXp) * 100) : 0}%`;
    pmPoints.textContent = `미배분 ${points}`;
    pmPoints.classList.toggle("has-points", points > 0);
  }

  function applyActiveTab(tab) {
    const previousTab = activeTab;
    activeTab = tab === "tree" ? "tree" : (tab === "gear" ? "gear" : (tab === "maps" ? "maps" : "skills"));
    const isSkills = activeTab === "skills";
    const isTree = activeTab === "tree";
    const isGear = activeTab === "gear";
    const isMaps = activeTab === "maps";
    const visible = !panelBackdrop.classList.contains("hidden");
    // 결정 308: 한 탭에서 난 조작 오류는 그 탭의 것이므로 탭을 옮기면 지운다.
    if (previousTab !== activeTab) {
      hideToast();
      sk2SlotError = null;
      if (window.poeGearModule && typeof window.poeGearModule.clearTransientErrors === "function") {
        window.poeGearModule.clearTransientErrors();
      }
    }

    tabBtnSkills.classList.toggle("active", isSkills);
    tabBtnTree.classList.toggle("active", isTree);
    if (tabBtnGear) tabBtnGear.classList.toggle("active", isGear);
    if (tabBtnMaps) tabBtnMaps.classList.toggle("active", isMaps);
    for (const [name, btn] of [["gear", tabBtnGear], ["maps", tabBtnMaps]]) {
      if (!btn) continue;
      const locked = isTabLocked(name);
      btn.classList.toggle("is-locked", locked);
      btn.title = locked ? "아직 열리지 않음" : "";
    }
    const lockedEntry = isTabLocked(activeTab) ? LOCKED_TABS[activeTab] : null;
    if (tabPanelLocked) {
      tabPanelLocked.classList.toggle("hidden", !lockedEntry);
      if (lockedEntry) {
        lockedTitle.textContent = lockedEntry.title;
        lockedText.textContent = lockedEntry.text;
      }
    }
    tabPanelSkills.classList.toggle("hidden", !isSkills || skillsGen1);
    if (tabPanelSkills2) tabPanelSkills2.classList.toggle("hidden", !isSkills || !skillsGen1);
    const gearGen1 = gearUsesGen1View();
    // 떠 있는 알림 배치는 세대 1 스킬 탭과 감정 장비 탭에만 쓴다(다른 탭은 기존처럼 머리줄 아래 띠).
    if (panelShell) {
      panelShell.classList.toggle("is-sk2", isSkills && skillsGen1);
      panelShell.classList.toggle("is-gear2", isGear && gearGen1 && !lockedEntry);
    }
    tabPanelTree.classList.toggle("hidden", !isTree);
    if (tabPanelGear) tabPanelGear.classList.toggle("hidden", !isGear || Boolean(lockedEntry) || gearGen1);
    if (tabPanelGear2) tabPanelGear2.classList.toggle("hidden", !isGear || Boolean(lockedEntry) || !gearGen1);
    if (tabPanelMaps) tabPanelMaps.classList.toggle("hidden", !isMaps || Boolean(lockedEntry));

    if (window.poeTreeModule && typeof window.poeTreeModule.setActive === "function") {
      window.poeTreeModule.setActive(isTree && visible);
    }
    if (window.poeGearModule && typeof window.poeGearModule.setActive === "function") {
      window.poeGearModule.setActive(isGear && visible && !lockedEntry);
    }
    if (window.poeMapsModule && typeof window.poeMapsModule.setActive === "function") {
      window.poeMapsModule.setActive(isMaps && visible && !lockedEntry);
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

  const lockedToSkills = document.getElementById("locked-to-skills");
  const lockedToTree = document.getElementById("locked-to-tree");
  if (lockedToSkills) lockedToSkills.onclick = () => tabBtnSkills.click();
  if (lockedToTree) lockedToTree.onclick = () => tabBtnTree.click();

  function kindBadge(kind) {
    switch (kind) {
      case "attack": return { text: "공격", cls: "badge-attack" };
      case "attack_melee": return { text: "근접 공격", cls: "badge-attack" };
      case "attack_projectile": return { text: "투사체 공격", cls: "badge-attack" };
      case "attack_bow": return { text: "활 공격", cls: "badge-attack" };
      case "trigger": return { text: "발동", cls: "badge-trigger" };
      case "spell":
      case "power": return { text: "주문", cls: "badge-spell" };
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

  // 게임의 화면 엔진이 그리는 <select> 목록은 패널 배율을 따르지 않고 못 고르는 항목도 흐리게 하지 않는다(결정 553).
  // 그래서 목록만 패널 안에 직접 그린다. 항목, 값, change 처리는 <select>가 그대로 맡는다.
  let openSelect = null;  // { select, box, index }

  function closeSelectList() {
    if (!openSelect) return;
    const { select, box } = openSelect;
    openSelect = null;
    box.remove();
    select.blur();  // 선택 상자에 초점이 남으면 탭 단축키가 듣지 않는다
  }

  function markSelectRow(index) {
    const { box } = openSelect;
    box.children[openSelect.index]?.classList.remove("is-active");
    openSelect.index = index;
    const row = box.children[index];
    if (!row) return;
    row.classList.add("is-active");
    if (row.offsetTop < box.scrollTop) box.scrollTop = row.offsetTop;
    else if (row.offsetTop + row.offsetHeight > box.scrollTop + box.clientHeight) {
      box.scrollTop = row.offsetTop + row.offsetHeight - box.clientHeight;
    }
  }

  function stepSelectRow(step) {
    const { options } = openSelect.select;
    for (let i = openSelect.index + step; i >= 0 && i < options.length; i += step) {
      if (!options[i].disabled) { markSelectRow(i); return; }
    }
  }

  function chooseSelectRow(index) {
    const { select } = openSelect;
    const option = select.options[index];
    if (!option || option.disabled) return;
    closeSelectList();
    if (select.selectedIndex === index) return;
    select.selectedIndex = index;
    select.dispatchEvent(new Event("change", { bubbles: true }));
  }

  function openSelectList(select) {
    const box = el("div", "select-list");
    [...select.options].forEach((option, index) => {
      const row = el("div", `select-list-row${option.disabled ? " is-disabled" : ""}`, option.textContent);
      row.addEventListener("mousemove", () => { if (!option.disabled && openSelect?.index !== index) markSelectRow(index); });
      row.addEventListener("click", () => chooseSelectRow(index));
      box.appendChild(row);
    });
    panelShell.appendChild(box);
    // 패널은 transform으로 커지므로 화면에서 잰 자리를 배율로 나눈다.
    const shell = panelShell.getBoundingClientRect();
    const rect = select.getBoundingClientRect();
    const scale = shell.width / panelShell.offsetWidth || 1;
    const gap = 3;
    const margin = 8;
    const above = (rect.top - shell.top) / scale - gap - margin;
    const below = (shell.bottom - rect.bottom) / scale - gap - margin;
    const upward = box.offsetHeight > below && above > below;
    box.style.minWidth = `${rect.width / scale}px`;
    box.style.maxHeight = `${Math.max(0, upward ? above : below)}px`;
    const left = Math.min((rect.left - shell.left) / scale, panelShell.clientWidth - box.offsetWidth - margin);
    box.style.left = `${Math.max(margin, left)}px`;
    box.style.top = `${upward ? above + margin - box.offsetHeight : (rect.bottom - shell.top) / scale + gap}px`;
    openSelect = { select, box, index: -1 };
    select.focus();
    markSelectRow(select.selectedIndex);
  }

  document.addEventListener("mousedown", (e) => {
    if (openSelect?.box.contains(e.target)) {
      e.preventDefault();  // 초점을 선택 상자에 남겨 키보드로도 이어서 고를 수 있게 한다
      return;
    }
    const wasOpen = openSelect?.select;
    closeSelectList();
    const select = e.target.closest?.("select.link-select");
    if (!select || select.disabled || e.button !== 0) return;
    e.preventDefault();  // 엔진의 목록이 함께 뜨지 않게 한다
    if (select !== wasOpen) openSelectList(select);
  }, true);

  document.addEventListener("keydown", (e) => {
    if (e.isComposing) return;
    if (!openSelect) {
      const select = e.target.closest?.("select.link-select");
      if (!select || select.disabled || !["Enter", " ", "ArrowDown", "ArrowUp"].includes(e.key)) return;
      e.preventDefault();
      openSelectList(select);
      return;
    }
    if (e.key === "ArrowDown") stepSelectRow(1);
    else if (e.key === "ArrowUp") stepSelectRow(-1);
    else if (e.key === "Enter" || e.key === " ") chooseSelectRow(openSelect.index);
    else if (e.key === "Escape" || e.key === "Tab") closeSelectList();
    e.preventDefault();
  }, true);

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

  function channelCost(stats, bloodMagic) {
    const costs = [];
    if (stats.manaCost > 0 || (!bloodMagic && !stats.lifeCost)) costs.push(`마나 ${stats.manaCost}`);
    if (stats.lifeCost > 0 || bloodMagic) costs.push(`생명 ${stats.lifeCost}`);
    return costs.join(" + ");
  }

  function formatSkillCost(stats, bloodMagic) {
    if (stats.costPerSecond) return "초당 " + channelCost(stats, bloodMagic);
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
      case "banner":
        if (b.seconds > 0) {
          runtimeLine(node, `깃발이 서 있습니다. ${b.seconds}초 남음${b.inside ? "" : " · 지금은 범위 밖"}`);
        } else {
          runtimeLine(node, `영광 ${b.glory ?? 0} / ${b.gloryCost ?? 0}`);
          runtimeTrack(node, Number(b.glory) || 0, Number(b.gloryCost) || 0, "runtime-fill-ward");
          if (!b.active) {
            runtimeLine(node, "꺼져 있습니다. 켠 뒤 영광을 모두 채우면 포효 키(파워)로 깃발을 세웁니다.", "runtime-empty");
          } else if (b.glory >= b.gloryCost) {
            runtimeLine(node, "포효 키(파워)로 깃발을 세울 수 있습니다.");
          } else {
            runtimeLine(node, "공격을 맞혀 영광을 모두 채우면 깃발을 세울 수 있습니다.", "runtime-empty");
          }
        }
        break;
      case "mark":
        if (b.count > 0) runtimeLine(node, `징표가 걸린 적 ${b.count}명 · ${b.seconds}초 남음`);
        else runtimeLine(node, "징표가 걸린 적이 없습니다. 적을 겨누고 포효 키(파워)로 겁니다.", "runtime-empty");
        break;
      case "offering":
        if (b.seconds > 0) runtimeLine(node, `공물 버프 ${b.seconds}초 남음`);
        else runtimeLine(node, "공물이 없습니다. 해골 소환수를 겨누고 포효 키(파워)로 씁니다.", "runtime-empty");
        break;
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
      top.appendChild(el("span", "gem-name", isNativeSpell ? gem.name : `${gem.name} ${gemLevelLabel(gem)}`));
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
          auraLabel = slot.auraWeaponUnmet
            ? `무기 필요 · 대기 해제 (-${sCost})`
            : reqUnmet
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
          opt.textContent = `칸 ${atk.slotIndex + 1} — ${atk.gem.name} ${gemLevelLabel(atk.gem)}`;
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
            ? `${gemLevelLabel(item)} · 소켓 ${item.socketedCount}/${item.socketCount}`
            : gemLevelLabel(item))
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
    if (option.help) {
      btn.classList.add("has-help");
      btn.appendChild(el("span", "sk2-help", option.help));
    }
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
        { label: `${opt.name}${levelText}`, right: `등급 ${opt.tier}`, help: opt.help, ok: opt.ok, reason: opt.reason },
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

  // ---- 결정 308: 세대 1 스킬 탭 ----
  // 왼쪽은 칸 행(문양·이름·원형 보조 소켓·핵심 수치·켜기 스위치), 오른쪽은 상황에 따라 바뀌는 한 열이다.
  // 빈 칸·빈 소켓을 누르면 오른쪽이 그 자리에 넣을 수 있는 후보만 앞에 둔 선택 창이 된다(상시 인벤토리 목록 없음).
  const SVG_NS = "http://www.w3.org/2000/svg";
  const GLYPH_PATHS = {
    spell: ["M12 2.5 20 7.2v9.6L12 21.5 4 16.8V7.2Z", "M12 2.5v19M4 7.2l8 4.8 8-4.8"],
    attack: ["M12 2.2 21.5 12 12 21.8 2.5 12Z", "M2.5 12h19M12 2.2v19.6"],
    buff: ["M12 2.8 20 8.6 17 19.5H7L4 8.6Z", "M12 2.8V19.5M4 8.6l8 3.4 8-3.4"],
    meta: ["M8.2 2.8h7.6l5.4 5.4v7.6l-5.4 5.4H8.2l-5.4-5.4V8.2Z", "M9.6 7h4.8l3.4 3.4v3.2L14.4 17H9.6l-3.4-3.4v-3.2Z"],
    support: ["M12 4.2a7.8 7.8 0 1 0 0 15.6 7.8 7.8 0 1 0 0-15.6Z", "M12 8.4v7.2M8.4 12h7.2"],
    native: ["M12 2.2 18.2 12 12 21.8 5.8 12Z", "M5.8 12h12.4M12 2.2v19.6"]
  };

  function gemTone(kind) {
    if (kind === "spell") return "spell";
    if (isAttackKind(kind)) return "attack";
    if (kind === "aura" || kind === "herald" || kind === "guard") return "buff";
    if (kind === "trigger") return "meta";
    if (kind === "support") return "support";
    if (kind === "nativeSpell") return "native";
    if (kind === "nativeAttack") return "attack";
    return "spell";
  }

  // 스카이림 원본에 연결한 칸은 실물 젬이 없어 레벨을 보이지 않는다.
  function isNativeKind(kind) {
    return kind === "nativeSpell" || kind === "nativeAttack";
  }

  function attackInputLabel(input) {
    return { normalAttack: "일반 공격", powerAttack: "강공격", bowRelease: "활 발사" }[input] || "";
  }

  function isHailGem(gem) {
    return gem.gemId === "gem.HailstormRounds";
  }

  // 활이 아니라 석궁으로 쏘는 공격
  function firesBolts(gem) {
    return gem.firesBolts === true;
  }

  function skillKindLabel(gem) {
    return firesBolts(gem) ? "석궁 공격" : gemKindLabel(gem.kind);
  }

  function skillInputLabel(gem, input) {
    return firesBolts(gem) && input === "bowRelease" ? "석궁 발사" : attackInputLabel(input);
  }

  function hailAmmoStatus(attack) {
    if (attack.hail !== true || !attack.resolved || attack.weaponMismatch ||
        !Number.isInteger(attack.loadedBolts) || !Number.isInteger(attack.capacity) ||
        attack.capacity <= 0 || attack.loadedBolts < 0 || attack.loadedBolts > attack.capacity) return null;
    return `${attack.loadedBolts}/${attack.capacity}발`;
  }

  // 원본 공격·활 젬 칸이 입력을 맡았는지와 발사 시 적용 상태.
  function nativeAttackStatus(slot) {
    const a = slot.nativeAttack;
    if (!a || !a.input) return null;
    const label = skillInputLabel(slot.gem, a.input);
    if (a.input === "bowRelease") {
      const bolts = firesBolts(slot.gem);
      const weapon = bolts ? "석궁" : "활";
      const fallback = bolts ? "평범한 볼트" : "평범한 화살";
      if (a.hooksMissing) return { text: `${weapon} 기능 연결 실패 · ${fallback}`, warn: true };
      if (a.weaponMismatch) return { text: `${weapon} 필요`, warn: true };
      if (!a.resolved && a.resolvedSlot >= 0) return { text: `${label}는 칸 ${a.resolvedSlot + 1}에서 적용 중`, warn: false };
      if (a.notReady) return { text: `미준비 · ${fallback}`, warn: true };
      if (a.requirementUnmet) return { text: `요구치 미달 · ${fallback}`, warn: true };
      if (slot.gem.kind === "attack_bow" && !a.resourceKnown) return { text: "발사 비용 확인 중", warn: false };
      if (a.insufficientMagicka) return { text: `매지카 부족 · ${fallback}`, warn: true };
      if (a.insufficientHealth) return { text: `생명 부족 · ${fallback}`, warn: true };
      if (isHailGem(slot.gem) && a.resolved && a.loadedBolts === 0) return { text: "탄약 비축 중 · 평범한 볼트", warn: true };
    }
    if (a.resolved && a.weaponMismatch) return { text: `지금 든 무기로는 꺼짐 · 원래 ${label}`, warn: true };
    if (a.resolved && a.cycloneFirst) return { text: "강공격을 누르면 사이클론이 대신 나감", warn: true };
    if (a.resolved) return { text: `${label}에 적용 중`, warn: false };
    if (a.resolvedSlot >= 0) return { text: `${label}은 칸 ${a.resolvedSlot + 1}에서 적용 중`, warn: false };
    return { text: `${label}에 적용되지 않음`, warn: true };
  }

  function gemLevelLabel(gem) {
    const bonus = Number(gem.effectiveLevel) - Number(gem.level);
    return bonus > 0 ? `Lv.${gem.level} (+${bonus})` : `Lv.${gem.level}`;
  }

  function gemKindLabel(kind) {
    if (kind === "nativeAttack") return "원본 공격";
    switch (gemTone(kind)) {
      case "attack": return "공격";
      case "buff": return kind === "herald" ? "전령" : (kind === "guard" ? "가드" : "버프");
      case "meta": return "메타";
      case "support": return "보조";
      case "native": return "원본 주문";
      default: return "주문";
    }
  }

  function glyph(tone, extraCls) {
    const svg = document.createElementNS(SVG_NS, "svg");
    svg.setAttribute("viewBox", "0 0 24 24");
    svg.setAttribute("class", `sk2-glyph tone-${tone}${extraCls ? ` ${extraCls}` : ""}`);
    svg.setAttribute("aria-hidden", "true");
    const [outline, facet] = GLYPH_PATHS[tone] || GLYPH_PATHS.spell;
    const body = document.createElementNS(SVG_NS, "path");
    body.setAttribute("d", outline);
    body.setAttribute("class", "glyph-body");
    const cut = document.createElementNS(SVG_NS, "path");
    cut.setAttribute("d", facet);
    cut.setAttribute("class", "glyph-cut");
    svg.appendChild(body);
    svg.appendChild(cut);
    return svg;
  }

  function numText(label, value, unit) {
    const span = el("span", "sk2-metric");
    span.appendChild(el("span", "sk2-metric-k", label));
    span.appendChild(el("span", "sk2-metric-v", `${value}${unit || ""}`));
    return span;
  }

  function slotSpiritCost(slot) {
    return (slot && slot.computed && slot.computed.spiritCost) ? Number(slot.computed.spiritCost) : 0;
  }

  function slotReservable(slot) {
    if (!slot || !slot.gem) return false;
    return slot.reservable === undefined
      ? (slot.gem.kind === "aura" || slot.gem.kind === "herald")
      : Boolean(slot.reservable);
  }

  function isMetaSlot(slot) {
    return Boolean(slot && slot.gem && slot.gem.kind === "trigger");
  }

  function sendSlotCommand(payload) {
    if (pendingBow && payload.slot === pendingBow.slot && payload.op !== "setBowSupports") return;
    const reqId = Number.isInteger(payload.reqId) ? payload.reqId : window.poeNextReqId();
    lastCommandSlot = Number.isInteger(payload.slot) ? { slot: payload.slot, op: payload.op, reqId } : null;
    sk2SlotError = null;
    sendCommand({ ...payload, reqId });
  }

  // 서버 응답이 마지막 칸 명령의 것인지. 응답에 op·reqId가 실려 있으면(게임) 둘 다 같아야 하고,
  // 실려 있지 않으면(예전 형식) 예전처럼 마지막 칸 명령의 응답으로 본다.
  function isSlotCommandReply(detail) {
    const d = detail || {};
    if (d.op === undefined && d.reqId === undefined) return true;
    return Boolean(lastCommandSlot && d.op === lastCommandSlot.op && Number(d.reqId) === lastCommandSlot.reqId);
  }

  // ---- 정신력 막대: 켜진 칸의 예약을 쌓아 보이고, 꺼진 젬의 스위치에 올리면 켰을 때를 미리 보인다 ----
  function renderSk2Spirit(data) {
    sk2SpiritBar.textContent = "";
    sk2SpiritNote.textContent = "";
    sk2SpiritNote.className = "sk2-spirit-note";
    const stats = data.stats || {};
    const max = Math.max(1, Number(stats.spiritMax ?? 100));
    const reserved = Number(stats.spiritReserved ?? 0);
    const parts = [];
    for (const slot of data.slots || []) {
      if (slot.occupied && slotReservable(slot) && slot.auraActive) {
        parts.push({ slot, cost: slotSpiritCost(slot) });
      }
    }
    // 요구치 미달이나 맞지 않는 무기로 꺼진 칸은 정신력 문제가 아니므로 빼고, 정신력이 모자라 적용되지 않은 칸만 모은다.
    const blocked = (data.slots || []).filter(s => s.occupied && slotReservable(s) && s.auraRequested && !s.auraActive &&
      !s.auraWeaponUnmet &&
      !(data.enforceGemRequirements !== false && s.computed && s.computed.requirementMet === false));
    for (const p of parts) {
      const seg = el("div", `sk2-spirit-seg tone-${gemTone(p.slot.gem.kind)}`);
      seg.style.width = `${Math.min(100, (p.cost / max) * 100)}%`;
      seg.title = `칸 ${p.slot.slotIndex + 1} ${p.slot.gem.name} ${p.cost}`;
      sk2SpiritBar.appendChild(seg);
    }
    let shown = reserved;
    if (sk2Hover) {
      const remain = Math.max(0, max - reserved);
      const after = reserved + sk2Hover.cost;
      const fits = after <= max;
      const seg = el("div", `sk2-spirit-seg sk2-spirit-preview${fits ? "" : " is-over"}`);
      seg.style.width = `${Math.min(remain, sk2Hover.cost) / max * 100}%`;
      sk2SpiritBar.appendChild(seg);
      shown = after;
      sk2SpiritNote.textContent = fits
        ? `켜면 ${after} / ${max} · 남음 ${max - after}`
        : `켜면 ${after} / ${max} · ${after - max} 부족`;
      sk2SpiritNote.classList.add(fits ? "is-preview" : "is-over");
    } else if (blocked.length > 0) {
      // 켜 두었지만 정신력이 모자라 적용되지 않은 칸을 막대 아래에도 알린다(U5).
      sk2SpiritNote.textContent = blocked.map(s =>
        `${s.gem.name} 켜려면 ${slotSpiritCost(s)} 필요 · 남음 ${Math.max(0, max - reserved)}`).join(" · ");
      sk2SpiritNote.classList.add("is-over");
    } else if (parts.length > 0) {
      sk2SpiritNote.textContent = parts.map(p => `${p.slot.gem.name} ${p.cost}`).join(" · ");
    } else {
      sk2SpiritNote.textContent = "켜 둔 버프·메타 젬이 없습니다.";
    }
    sk2SpiritText.textContent = `${shown} / ${max}`;
    sk2SpiritText.classList.toggle("is-over", shown > max);
  }

  // ---- 왼쪽: 칸 행 ----
  function sk2Switch(slot, data) {
    const isOn = Boolean(slot.auraActive);
    const isRequested = Boolean(slot.auraRequested);
    const cost = slotSpiritCost(slot);
    let state = "off";
    let label = "꺼짐";
    let title = `켜면 정신력 ${cost}을 예약합니다.`;
    if (isOn) {
      state = "on";
      label = "켜짐";
      title = `정신력 ${cost}을 예약하고 있습니다. 누르면 끕니다.`;
    } else if (isRequested) {
      state = "blocked";
      const reqUnmet = data.enforceGemRequirements !== false &&
        Boolean(slot.computed && slot.computed.requirementMet === false);
      label = slot.auraWeaponUnmet ? "무기 필요" : reqUnmet ? "요구치 미달" : "정신력 부족";
      title = slot.auraWeaponUnmet
        ? "든 무기로는 쓸 수 없어 꺼져 있습니다. 무기를 들면 저절로 켜집니다. 누르면 켜기를 취소합니다."
        : "켜 두었지만 적용되지 않았습니다. 누르면 켜기를 취소합니다.";
    }
    const btn = el("button", `sk2-switch is-${state}`);
    btn.type = "button";
    btn.title = title;
    btn.setAttribute("role", "switch");
    btn.setAttribute("aria-checked", isOn ? "true" : "false");
    btn.appendChild(el("span", "sk2-switch-dot"));
    btn.appendChild(el("span", "sk2-switch-label", label));
    btn.appendChild(el("span", "sk2-switch-cost", String(cost)));
    btn.onmouseenter = () => {
      if (!isOn && !isRequested) {
        sk2Hover = { slot: slot.slotIndex, cost };
        renderSk2Spirit(data);
      }
    };
    btn.onmouseleave = () => {
      if (sk2Hover) {
        sk2Hover = null;
        renderSk2Spirit(data);
      }
    };
    btn.onclick = (ev) => {
      ev.stopPropagation();
      sk2Hover = null;
      sendSlotCommand({ op: "toggleAura", reqId: window.poeNextReqId(), slot: slot.slotIndex });
    };
    return btn;
  }

  function sk2SocketButtons(slot, data) {
    const gem = slot.gem;
    const box = el("div", "sk2-sockets");
    const children = gem.socketedGems || [];
    const meta = isMetaSlot(slot);
    for (let i = 0; i < gem.socketCount; ++i) {
      const child = children[i];
      const b = el("button", "sk2-socket");
      b.type = "button";
      if (child) {
        b.classList.add("is-filled", `tone-${gemTone(child.kind)}`);
        b.title = child.kind === "nativeSpell" ? `${child.name} (원본 주문)` : `${child.name} Lv.${child.level}`;
        const runtimeView = meta ? findMetaChildView(slot, child, i) : null;
        if (child.hasTarget === false || child.reason || (runtimeView && !runtimeView.valid)) b.classList.add("is-inert");
        b.onclick = (ev) => {
          ev.stopPropagation();
          selectSk2Slot(slot.slotIndex, data);
        };
      } else {
        b.classList.add("is-empty");
        b.title = meta ? "빈 소켓: 원본 주문이나 보조 젬을 담습니다" : "빈 보조 소켓";
        b.appendChild(el("span", "sk2-socket-plus", "+"));
        if (sk2Mode === "picker" && sk2Picker && sk2Picker.kind === "socket" && sk2Picker.slot === slot.slotIndex) {
          b.classList.add("is-target");
        }
        b.onclick = (ev) => {
          ev.stopPropagation();
          openSk2Picker({ kind: "socket", slot: slot.slotIndex, meta }, data);
        };
      }
      box.appendChild(b);
    }
    return box;
  }

  function sk2Metrics(slot, data) {
    const box = el("div", "sk2-metrics");
    const gem = slot.gem;
    if (gem.kind === "nativeSpell" && slot.nativeComputed) {
      const nc = slot.nativeComputed;
      box.appendChild(numText("피해", `×${nc.damageMult}`));
      box.appendChild(numText("치명", nc.cannotCrit ? "불가" : `${nc.critPct}%`));
      return box;
    }
    if (slot.nativeAttack) {
      box.appendChild(numText("피해", `×${slot.nativeAttack.hitDamageMult}`));
      if (gem.kind === "attack_bow") {
        const a = slot.nativeAttack;
        box.dataset.bowMetrics = String(slot.slotIndex);
        if (a.magickaCost > 0 || !a.healthCost) box.appendChild(numText("매지카", a.resourceKnown ? String(a.magickaCost) : "…"));
        if (a.healthCost > 0) box.appendChild(numText("생명", String(a.healthCost)));
        const ammo = isHailGem(gem) ? hailAmmoStatus(a) : null;
        if (ammo !== null) box.appendChild(numText("탄약", ammo));
      }
      if ((slot.nativeAttack.costMult ?? 1) > 1 && slot.nativeAttack.input === "powerAttack") {
        box.appendChild(numText("기력", `×${slot.nativeAttack.costMult}`));
      }
      return box;
    }
    const c = slot.computed;
    if (!c) return box;
    if (slotReservable(slot) || isMetaSlot(slot)) {
      return box;
    }
    // 징표와 공물은 피해를 주지 않는다.
    if (gem.kind !== "power") {
      box.appendChild(numText("피해", c.avgDamage));
      box.appendChild(numText("치명", c.critPct, "%"));
    }
    if (c.costPerSecond) {
      box.appendChild(numText("초당", channelCost(c, data.stats?.bloodMagic)));
      return box;
    }
    const cost = (c.lifeCost > 0 || data.stats?.bloodMagic) ? `생명 ${c.lifeCost}` : `${c.manaCost}`;
    box.appendChild(numText((c.lifeCost > 0 || data.stats?.bloodMagic) ? "비용" : "마나", cost));
    return box;
  }

  // 행 안의 실행 상태(짧게). 자세한 설명은 오른쪽 상세의 fillSlotRuntime이 맡는다.
  function fillSk2RowRuntime(node, slot) {
    node.textContent = "";
    node.className = "sk2-row-runtime";
    const m = slot.meta;
    const b = slot.buff;
    if (m) {
      if (m.pending) {
        node.appendChild(el("span", "sk2-rt-text is-pending", "에너지 계산 중…"));
        return;
      }
      if (!m.valuesLoaded) {
        node.appendChild(el("span", "sk2-rt-text is-error", "수치를 읽지 못해 발동하지 않음"));
        return;
      }
      const energy = Number(m.energy) || 0;
      const maxEnergy = Number(m.maxEnergy) || 0;
      const bar = el("div", "sk2-rt-bar tone-meta");
      const fill = el("div", "sk2-rt-fill");
      fill.style.width = `${maxEnergy > 0 ? Math.min(100, (energy / maxEnergy) * 100) : 0}%`;
      bar.appendChild(fill);
      node.appendChild(bar);
      node.appendChild(el("span", "sk2-rt-text", `에너지 ${energy} / ${maxEnergy}`));
      node.appendChild(el("span", "sk2-rt-sub", `발동 ${m.triggers ?? 0}`));
      const natives = (slot.gem.socketedGems || []).filter(ch => ch.kind === "nativeSpell");
      if (natives.length === 0) {
        node.appendChild(el("span", "sk2-rt-sub is-warn", "담긴 주문 없음"));
      }
      return;
    }
    if (!b || !b.active) {
      node.classList.add("hidden");
      return;
    }
    if (b.pending) {
      node.appendChild(el("span", "sk2-rt-text is-pending", "상태 확인 중…"));
      return;
    }
    const addBar = (value, max, tone) => {
      const bar = el("div", `sk2-rt-bar tone-${tone}`);
      const fill = el("div", "sk2-rt-fill");
      fill.style.width = `${max > 0 ? Math.min(100, (value / max) * 100) : 0}%`;
      bar.appendChild(fill);
      node.appendChild(bar);
    };
    switch (b.kind) {
      case "ironWard":
        addBar(Number(b.stored) || 0, Number(b.maxStored) || 0, "ward");
        node.appendChild(el("span", "sk2-rt-text", `저장 ${b.stored ?? 0} / ${b.maxStored ?? 0}`));
        node.appendChild(el("span", "sk2-rt-sub", "포효 키로 방출"));
        break;
      case "arcticArmour":
        addBar(Number(b.stages) || 0, Number(b.maxStages) || 0, "frost");
        node.appendChild(el("span", "sk2-rt-text", `단계 ${b.stages ?? 0} / ${b.maxStages ?? 0}`));
        node.appendChild(el("span", "sk2-rt-sub", `폭발 ${b.bursts ?? 0}`));
        break;
      case "banner":
        if (b.seconds > 0) {
          node.appendChild(el("span", "sk2-rt-text", `깃발 ${b.seconds}초`));
          if (!b.inside) node.appendChild(el("span", "sk2-rt-sub is-warn", "범위 밖"));
          break;
        }
        addBar(Number(b.glory) || 0, Number(b.gloryCost) || 0, "ward");
        node.appendChild(el("span", "sk2-rt-text", `영광 ${b.glory ?? 0} / ${b.gloryCost ?? 0}`));
        node.appendChild(el("span", "sk2-rt-sub", "포효 키로 설치"));
        break;
      case "mark":
        node.appendChild(el("span", "sk2-rt-text", `징표 ${b.count} · ${b.seconds}초`));
        break;
      case "offering":
        node.appendChild(el("span", "sk2-rt-text", `공물 ${b.seconds}초`));
        break;
      case "timeOfNeed":
        node.appendChild(el("span", "sk2-rt-text", `다음 회복 ${b.nextRecoverySec ?? 0}초`));
        node.appendChild(el("span", "sk2-rt-sub", `회복 ${b.recoveries ?? 0}`));
        break;
      default:
        node.appendChild(el("span", "sk2-rt-text is-error", "수치를 읽지 못해 효과 없음"));
        break;
    }
  }

  function sk2Row(slot, data) {
    const row = el("div", "sk2-row");
    row.dataset.slot = String(slot.slotIndex);
    row.appendChild(el("span", "sk2-slot-num", String(slot.slotIndex + 1).padStart(2, "0")));

    if (!slot.occupied || !slot.gem) {
      row.classList.add("is-empty");
      const btn = el("button", "sk2-empty-btn", "+ 스킬 넣기");
      btn.type = "button";
      if (sk2Mode === "picker" && sk2Picker && sk2Picker.kind === "equip" && sk2Picker.slot === slot.slotIndex) {
        row.classList.add("is-target");
      }
      btn.onclick = () => openSk2Picker({ kind: "equip", slot: slot.slotIndex, meta: false }, data);
      row.appendChild(btn);
      if (sk2SlotError && sk2SlotError.slot === slot.slotIndex) {
        row.appendChild(el("div", "sk2-row-error is-empty-slot", sk2SlotError.message));
      }
      return row;
    }

    const gem = slot.gem;
    const tone = gemTone(gem.kind);
    if (sk2Mode !== "grant" && sk2Selected === slot.slotIndex) row.classList.add("is-selected");
    if (slotReservable(slot) && slot.auraActive) row.classList.add("is-on");
    row.classList.add(`tone-${tone}`);

    const head = el("div", "sk2-row-head");
    head.appendChild(glyph(tone));
    const names = el("div", "sk2-names");
    const nameLine = el("button", "sk2-name");
    nameLine.type = "button";
    nameLine.title = gem.name;
    nameLine.setAttribute("aria-controls", "sk2-side");
    nameLine.setAttribute("aria-pressed", String(row.classList.contains("is-selected")));
    nameLine.appendChild(el("span", "sk2-name-text", gem.name));
    if (!isNativeKind(gem.kind)) nameLine.appendChild(el("span", "sk2-level", gemLevelLabel(gem)));
    names.appendChild(nameLine);
    const sub = el("div", "sk2-sub", skillKindLabel(gem));
    const attackStatus = nativeAttackStatus(slot);
    if (attackStatus) {
      const status = el("span", attackStatus.warn ? "sk2-sub-warn" : "sk2-sub-tag", attackStatus.text);
      if (slot.nativeAttack.input === "bowRelease") status.dataset.bowStatus = String(slot.slotIndex);
      sub.appendChild(status);
    }
    if (slot.powerSlot) sub.appendChild(el("span", "sk2-sub-tag", "파워 · 포효 키"));
    if (gem.reason) sub.appendChild(el("span", "sk2-sub-warn", gem.reason));
    if (slot.computed && slot.computed.requirementMet === false) {
      sub.appendChild(el("span", "sk2-sub-warn", data.enforceGemRequirements === false ? "요구치 미달" : "요구치 미달 · 쓸 수 없음"));
    }
    names.appendChild(sub);
    head.appendChild(names);
    head.appendChild(sk2SocketButtons(slot, data));
    head.appendChild(sk2Metrics(slot, data));

    const tail = el("div", "sk2-row-tail");
    if (slotReservable(slot)) tail.appendChild(sk2Switch(slot, data));
    const btnOut = el("button", "sk2-icon-btn", "×");
    btnOut.type = "button";
    btnOut.title = "이 칸에서 빼기";
    btnOut.setAttribute("aria-label", `칸 ${slot.slotIndex + 1} 비우기`);
    btnOut.onclick = (ev) => {
      ev.stopPropagation();
      if (sk2Selected === slot.slotIndex) sk2Selected = null;
      sendSlotCommand({ op: "unequip", reqId: window.poeNextReqId(), slot: slot.slotIndex });
    };
    tail.appendChild(btnOut);
    head.appendChild(tail);
    row.appendChild(head);

    if (slot.meta || slot.buff) {
      const rt = el("div", "sk2-row-runtime");
      rt.dataset.sk2Runtime = String(slot.slotIndex);
      fillSk2RowRuntime(rt, slot);
      row.appendChild(rt);
    }
    if (sk2SlotError && sk2SlotError.slot === slot.slotIndex) {
      row.appendChild(el("div", "sk2-row-error", sk2SlotError.message));
    }
    row.onclick = e => {
      bowView = null;
      selectSk2Slot(slot.slotIndex, data);
      if (e.detail === 0) {
        const choice = sk2SideEl.querySelector(".bow-choices [aria-pressed=true]");
        const current = sk2Rows.querySelector(".is-selected .sk2-name");
        (choice || current)?.focus({ preventScroll: true });
      }
    };
    return row;
  }

  function selectSk2Slot(slotIndex, data) {
    sk2Selected = slotIndex;
    sk2Mode = "detail";
    sk2Picker = null;
    renderSkills2(data);
  }

  // ---- 오른쪽: 선택 창 ----
  function equipCandidates(data) {
    return (data.inventory || []).filter(item => item.kind !== "support");
  }

  function supportCandidates(data) {
    return (data.inventory || []).filter(item => item.kind === "support");
  }

  function pickerSources(picker, data) {
    const gen1Native = data.nativeSpells || [];
    if (picker.kind === "equip") {
      return [
        { key: "gems", label: "스킬 젬", count: equipCandidates(data).length },
        { key: "nativeSpells", label: "원본 주문", count: gen1Native.length },
        { key: "nativeAttacks", label: "원본 공격", count: (data.nativeAttacks || []).length }
      ];
    }
    if (picker.meta) {
      return [
        { key: "nativeSpells", label: "담을 주문", count: gen1Native.length },
        { key: "gems", label: "보조 젬", count: supportCandidates(data).length }
      ];
    }
    return [{ key: "gems", label: "보조 젬", count: supportCandidates(data).length }];
  }

  function openSk2Picker(picker, data) {
    const slot = (data.slots || [])[picker.slot];
    let label = `칸 ${picker.slot + 1}에 넣기`;
    if (picker.kind === "socket" && slot && slot.gem) {
      const used = (slot.gem.socketedGems || []).length;
      label = `칸 ${picker.slot + 1} · ${slot.gem.name} — ${picker.meta ? "소켓" : "보조 소켓"} ${used + 1}`;
    }
    const sources = pickerSources(picker, data);
    // 빈 칸은 가진 스킬 젬이 있으면 그것부터, 메타 소켓은 담을 주문부터(결정 299·308).
    let source = sources[0].key;
    if (picker.kind === "equip" && sources[0].count === 0 && sources[1].count > 0) source = "nativeSpells";
    sk2Picker = { ...picker, label, source, scroll: 0 };
    sk2Mode = "picker";
    // 빈 칸에 넣을 때는 앞서 고른 행의 강조를 지워 대상 칸 하나만 눈에 띄게 한다.
    sk2Selected = slot && slot.occupied ? picker.slot : null;
    renderSkills2(data);
  }

  function closeSk2Picker(data) {
    sk2Picker = null;
    sk2Mode = "detail";
    renderSkills2(data);
  }

  // 고른 뒤에는 창을 먼저 닫고 명령을 보낸다. 응답(패널 갱신)이 같은 호출 안에서 바로 와도
  // 닫으면서 그리는 화면이 그 새 데이터를 옛 데이터로 덮지 않게 한다.
  function pickAndClose(p, data, payload) {
    closeSk2Picker(lastPanelData || data);
    // 빈 칸에 넣을 때는 닫으며 그린 화면에서 아직 빈 칸이라 선택이 풀리므로, 그린 뒤에 다시 고른다.
    // 넣기가 실패해 칸이 비어 있으면 다음 그리기(renderSkills2)가 선택을 푼다.
    sk2Selected = p.slot;
    sendSlotCommand(payload);
  }

  function pickerItemButton(opts) {
    const btn = el("button", "sk2-pick");
    btn.type = "button";
    btn.appendChild(glyph(opts.tone, "sk2-pick-glyph"));
    const body = el("div", "sk2-pick-body");
    const top = el("div", "sk2-pick-top");
    top.appendChild(el("span", "sk2-pick-name", opts.name));
    if (opts.level) top.appendChild(el("span", "sk2-level", opts.level));
    body.appendChild(top);
    if (opts.tags && opts.tags.length > 0) {
      body.appendChild(el("div", "sk2-pick-tags", opts.tags.join(" · ")));
    }
    if (opts.help) body.appendChild(el("div", "sk2-help", opts.help));
    if (!opts.ok) {
      btn.classList.add("is-blocked");
      btn.disabled = true;
      body.appendChild(el("div", "sk2-pick-reason", opts.reason || "이 자리에 넣을 수 없습니다."));
    }
    btn.appendChild(body);
    if (opts.right) btn.appendChild(el("span", "sk2-pick-right", opts.right));
    if (opts.ok) btn.onclick = opts.onPick;
    return btn;
  }

  function renderSk2Picker(data) {
    const p = sk2Picker;
    const side = sk2SideEl;
    const head = el("div", "sk2-side-head");
    head.appendChild(el("h2", "sk2-side-title", p.label));
    const btnX = el("button", "sk2-icon-btn sk2-close", "×");
    btnX.type = "button";
    btnX.setAttribute("aria-label", "선택 창 닫기");
    btnX.onclick = () => closeSk2Picker(data);
    head.appendChild(btnX);
    side.appendChild(head);

    const sources = pickerSources(p, data);
    if (sources.length > 1) {
      const tabs = el("div", "sk2-tabs");
      for (const s of sources) {
        const t = el("button", `sk2-tab${p.source === s.key ? " is-active" : ""}`);
        t.type = "button";
        t.appendChild(el("span", "", s.label));
        t.appendChild(el("span", "sk2-tab-count", String(s.count)));
        t.onclick = () => {
          p.source = s.key;
          p.scroll = 0;
          renderSkills2(data);
        };
        tabs.appendChild(t);
      }
      side.appendChild(tabs);
    }
    if (p.source === "nativeSpells") {
      const chips = el("div", "sk2-chips");
      for (const f of [{ key: "all", label: "전체" }, { key: "projectile", label: "투사체" }, { key: "area", label: "범위" }]) {
        const c = el("button", `sk2-chip${nativeSpellFilter === f.key ? " is-active" : ""}`, f.label);
        c.type = "button";
        c.onclick = () => {
          nativeSpellFilter = f.key;
          p.scroll = 0;
          renderSkills2(data);
        };
        chips.appendChild(c);
      }
      side.appendChild(chips);
    }

    const list = el("div", "sk2-pick-list");
    const entries = [];
    if (p.source === "nativeAttacks") {
      for (const at of data.nativeAttacks || []) {
        const bound = at.boundSlots || [];
        entries.push({
          ok: true,
          node: pickerItemButton({
            tone: "attack", name: at.name, tags: [], help: at.description, ok: true, reason: "",
            right: bound.length > 0 ? `연결: 칸 ${bound.map(b => b + 1).join("·")}` : "",
            onPick: () => pickAndClose(p, data, { op: "bindNativeAttack", reqId: window.poeNextReqId(), slot: p.slot, bindingId: at.bindingId })
          })
        });
      }
    } else if (p.source === "nativeSpells") {
      const spells = (data.nativeSpells || []).filter(sp => {
        if (nativeSpellFilter === "projectile") return Boolean(sp.isProjectile);
        if (nativeSpellFilter === "area") return Boolean(sp.isArea);
        return true;
      });
      for (const sp of spells) {
        let ok = true;
        let reason = "";
        const linked = [];
        if (sp.boundSlot >= 0) linked.push(`칸 ${sp.boundSlot + 1}`);
        if (Array.isArray(sp.metaSlots) && sp.metaSlots.length > 0) linked.push(`메타 ${sp.metaSlots.map(m => m + 1).join("·")}`);
        if (p.kind === "socket" && p.meta) {
          const check = (Array.isArray(sp.metaChecks) ? sp.metaChecks.find(c => c.slot === p.slot) : null)
            || { ok: false, reason: "이 메타 칸의 판정을 받지 못했습니다. 패널을 다시 열어 주세요." };
          ok = Boolean(check.ok);
          reason = check.reason || "";
        }
        entries.push({
          ok,
          node: pickerItemButton({
            tone: "native", name: sp.name, tags: (sp.tags || []).slice(0, 3), ok, reason,
            right: linked.length > 0 ? `연결: ${linked.join(", ")}` : (sp.school || ""),
            onPick: () => {
              pickAndClose(p, data, p.kind === "socket"
                ? { op: "bindNativeSpellInMeta", reqId: window.poeNextReqId(), slot: p.slot, bindingId: sp.bindingId }
                : { op: "bindNativeSpell", reqId: window.poeNextReqId(), slot: p.slot, bindingId: sp.bindingId });
            }
          })
        });
      }
    } else {
      const items = p.kind === "equip" ? equipCandidates(data) : supportCandidates(data);
      for (const item of items) {
        let ok = !item.reason;
        let reason = item.reason || "";
        if (ok && p.kind === "socket" && p.meta && item.metaBlock) {
          ok = false;
          reason = item.metaBlock;
        }
        if (ok && p.kind === "socket" && Array.isArray(item.slotChecks)) {
          const check = item.slotChecks.find(c => c.slot === p.slot);
          if (check && !check.ok) {
            ok = false;
            reason = check.reason || "이 스킬과 호환되지 않습니다.";
          }
        }
        const detail = item.tracked
          ? (item.socketCount > 0 ? `소켓 ${item.socketedCount}/${item.socketCount}` : "보관")
          : `×${item.count}`;
        entries.push({
          ok,
          node: pickerItemButton({
            tone: gemTone(item.kind), name: item.name,
            level: item.tracked ? gemLevelLabel(item) : "",
            tags: [skillKindLabel(item)], help: item.help, ok, reason, right: detail,
            onPick: () => {
              pickAndClose(p, data, p.kind === "equip"
                ? { op: "equip", reqId: window.poeNextReqId(), slot: p.slot, gemId: item.gemId,
                    ownerFormId: item.ownerFormId || 0, uniqueId: item.uniqueId || 0 }
                : { op: "socket", reqId: window.poeNextReqId(), slot: p.slot, spellIdx: -1, gemId: item.gemId,
                    ownerFormId: item.ownerFormId || 0, uniqueId: item.uniqueId || 0 });
            }
          })
        });
      }
    }
    const usable = entries.filter(e => e.ok);
    const blocked = entries.filter(e => !e.ok);
    if (entries.length === 0) {
      list.appendChild(el("div", "sk2-empty-note", p.source === "nativeAttacks" ? "연결할 수 있는 원본 공격이 없습니다."
        : p.source === "nativeSpells"
        ? "익힌 스카이림 마법이 없습니다. 주문서를 읽어 배우면 여기에 나옵니다."
        : (p.kind === "equip" ? "가방에 넣을 스킬 젬이 없습니다. 미가공 젬을 새기면 생깁니다." : "가방에 보조 젬이 없습니다. 미가공 보조 젬을 새기면 생깁니다.")));
    } else if (usable.length === 0) {
      list.appendChild(el("div", "sk2-empty-note", "지금 이 자리에 넣을 수 있는 것이 없습니다. 아래에 이유가 있습니다."));
    }
    for (const e of usable) list.appendChild(e.node);
    if (blocked.length > 0 && usable.length > 0) {
      list.appendChild(el("div", "sk2-list-divider", "넣을 수 없음"));
    }
    for (const e of blocked) list.appendChild(e.node);
    list.onscroll = () => { p.scroll = list.scrollTop; };
    side.appendChild(list);
    side.appendChild(el("div", "sk2-side-foot", "고르면 바로 넣고 창이 닫힙니다."));
    // 패널 갱신으로 다시 그려도 보던 위치를 지킨다. 문서에 붙인 직후라 바로 맞출 수 있고,
    // 다음 프레임으로 미루면 그 사이 끼어든 다른 그리기가 위치를 잃는다.
    list.scrollTop = p.scroll || 0;
  }

  // ---- 오른쪽: 선택 칸 상세 ----
  function sk2DetailStats(slot, data) {
    const grid = el("div", "sk2-kv");
    const add = (k, v) => {
      grid.appendChild(el("span", "sk2-kv-k", k));
      grid.appendChild(el("span", "sk2-kv-v", v));
    };
    const chainStats = (stats, title = "연쇄") => {
      if (!(stats.chainCount > 0)) return;
      add(title, `+${stats.chainCount}`);
      if (Number.isFinite(stats.afterChainDamageMult) && stats.afterChainDamageMult !== 1) {
        add("연쇄 후 명중 피해", `×${Number(stats.afterChainDamageMult.toFixed(2))}`);
      }
    };
    const gem = slot.gem;
    if (gem.kind === "nativeSpell" && slot.nativeComputed) {
      const nc = slot.nativeComputed;
      add("원본 피해", `×${nc.damageMult}`);
      if ((nc.passiveDamageMult ?? 1) !== 1) add("그중 노드·장비", `×${nc.passiveDamageMult}`);
      add("치명타", nc.cannotCrit ? "불가" : `${nc.critPct}%`);
      add("마나 비용", `×${nc.manaCostMult}`);
      if (Number.isFinite(nc.castSpeedMult)) add("시전 속도", `×${nc.castSpeedMult}`);
      if ((nc.penetrationPct ?? 0) > 0) add("저항 관통", `${nc.penetrationPct}%`);
      if ((nc.additionalProjectiles ?? 0) > 0) add("추가 투사체", `+${nc.additionalProjectiles}`);
      chainStats(nc);
      if (nc.areaSizeIgnored) add("범위 크기 보조", "원본 주문에는 적용 안 됨");
      return grid;
    }
    if (slot.nativeAttack) {
      const na = slot.nativeAttack;
      const status = nativeAttackStatus(slot);
      if (status && !na.comparison) add("상태", status.text);
      add("적중 피해", `×${na.hitDamageMult}`);
      if ((na.weaponDamageMult ?? 1) !== 1) add("그중 무기", `×${na.weaponDamageMult}`);
      if ((na.passiveDamageMult ?? 1) !== 1) add("그중 노드·장비", `×${na.passiveDamageMult}`);
      if (na.input === "bowRelease") {
        grid.dataset.bowDetails = String(slot.slotIndex);
        add("필요 무기", `${firesBolts(gem) ? "석궁" : "활"} · 장착 ${na.weaponMismatch ? "필요" : "중"}`);
        if (gem.kind === "attack_bow" && (na.magickaCost > 0 || !na.healthCost))
          add("발사당 매지카", na.resourceKnown ? `${na.magickaCost}${na.insufficientMagicka ? " · 부족" : ""}` : "확인 중");
        if (na.healthCost > 0) add("발사당 생명", `${na.healthCost}${na.insufficientHealth ? " · 부족" : ""}`);
        if (!na.resolved && (na.requirementUnmet || na.notReady)) add("사용 조건", na.notReady ? "미준비" : "요구치 미달");
        if (isHailGem(gem)) {
          const ammo = hailAmmoStatus(na);
          if (ammo !== null) {
            add("탄약", ammo);
            if (Number.isInteger(na.reloadMs) && na.reloadMs > 0) add("볼트 생성", `${na.reloadMs / 1000}초마다 1발`);
          }
          add("일제사격", "장전한 볼트 전부 발사");
          if (!na.weaponMismatch && na.extraRain === 1) add("추가 비 투사체", "+1발");
        } else {
          // 추가 투사체도 함께 흩어지는 파편이라 파편 수에 이미 들어 있다.
          if (na.fragments > 0) add("파편", `${na.fragments}개`);
          else if (na.additionalProjectiles > 0) add("추가 화살", String(na.additionalProjectiles));
          if (na.pierceCount > 0) add("관통", `${na.pierceCount}회`);
          if (na.forkEnabled) add("갈래", "적중 후 두 발");
          chainStats(na, na.beamChain ? "번개 줄기 연쇄" : "화살 연쇄");
        }
        if (na.critChanceMult !== undefined && na.critChanceMult !== 1) add("치명타 확률", `×${na.critChanceMult}`);
        if (na.critBonusMult !== undefined && na.critBonusMult !== 1) add("치명타 추가 피해", `×${na.critBonusMult}`);
      }
      if (na.input === "powerAttack") add("기력 비용", `×${na.costMult}`);
      // 횟수는 이 입력을 지금 맡은 칸에만 보인다(같은 공격을 연결해 둔 다른 칸이 터뜨린 것으로 읽히지 않게).
      const since = (count) => (na.resolved ? ` · 불러온 뒤 ${count ?? 0}번` : "");
      if (na.aftershockChancePct > 0) add("여진", `${na.aftershockChancePct}%${since(na.aftershockCount)}`);
      if (na.ancestralIntervalSec > 0) add("조상 강화", `${na.ancestralIntervalSec}초마다 피해 ×${na.ancestralDamageMult}${since(na.ancestralCount)}`);
      return grid;
    }
    const c = slot.computed;
    if (!c) return grid;
    if (slotReservable(slot)) {
      add("정신력 예약", String(c.spiritCost ?? 0));
      add("상태", slot.auraActive ? "켜짐" : slot.auraWeaponUnmet ? "무기를 들면 켜짐" : (slot.auraRequested ? "켜 두었지만 적용 안 됨" : "꺼짐"));
      if (slot.triggerCount !== undefined) add("발동", `불러온 뒤 ${slot.triggerCount}번`);
      if (c.gloryCost > 0) add("필요 영광", String(c.gloryCost));
      return grid;
    }
    if (isMetaSlot(slot)) {
      add("정신력 예약", String(c.spiritCost ?? 0));
      return grid;
    }
    if (slot.gem.kind === "power") {
      add("비용", formatSkillCost(c, data.stats?.bloodMagic).replace("마나 비용 ", "마나 "));
      if (c.cooldownSec > 0) add("재사용 대기", `${c.cooldownSec}초`);
      return grid;
    }
    add("평균 피해", String(c.avgDamage));
    add("치명타", `${c.critPct}%`);
    add("비용", formatSkillCost(c, data.stats?.bloodMagic).replace("마나 비용 ", "마나 "));
    add("범위", `×${c.areaMult}`);
    if (c.gloryCost > 0) add("영광", `${c.glory ?? 0} / ${c.gloryCost}`);
    if ((c.projectileCount ?? 1) > 1) add("투사체", String(c.projectileCount));
    chainStats(c);
    if ((c.pierceCount ?? 0) > 0) add("관통", `+${c.pierceCount}`);
    return grid;
  }

  const bowLabels = ["두 젬 제외", "다중 사격 I", "관통 I", "함께 연결"];
  const bowHints = [
    "다중 사격 I과 관통 I만 뺍니다. 다른 보조는 유지합니다.",
    "흩어진 적에게 유리합니다. 한 발의 피해는 줄어듭니다.",
    "일렬로 선 적에게 유리합니다. 관통 뒤에는 피해가 줄어듭니다.",
    "두 소켓을 사용해 여러 갈래로 쏘고 앞줄을 꿰뚫습니다."
  ];

  // 두 젬의 역할을 나타내는 문양. 실제 발사 수와 관통 횟수는 DLL의 계산표를 따른다.
  function bowMark(choice) {
    const svg = document.createElementNS(SVG_NS, "svg");
    svg.setAttribute("viewBox", "0 0 96 72");
    svg.setAttribute("aria-hidden", "true");
    const path = (d, cls, angle = 0) => {
      const node = document.createElementNS(SVG_NS, "path");
      node.setAttribute("d", d);
      node.setAttribute("class", cls);
      if (angle) node.setAttribute("transform", "rotate(" + angle + " 48 63)");
      svg.appendChild(node);
    };
    path("M22 52A30 30 0 1 1 74 52M18 37h7m46 0h7M29 18l-4-4m42 4 4-4M36 62l-8-4m32 4 8-4", "orbit");
    if (choice & 2) {
      path("M10 34 48 21 86 34 48 47Z", "plane");
      path("M10 34 48 39 86 34M10 34 48 28 86 34", "orbit");
    }
    for (const angle of choice & 1 ? [-40, 40, 0] : [0]) {
      path("M48 62V15M44 56l4 5 4-5M44 51l4 5 4-5", "flight", angle);
      path("M48 3 42 21 48 16 54 21Z", "tip", angle);
      if (choice & 2) path("M48 25 51 29 48 33 45 29Z", "tip", angle);
    }
    path("M48 61 52 65 48 69 44 65Z", "tip");
    return svg;
  }

  function bowRecord(last) {
    const record = el("section", "bow-last");
    record.appendChild(el("h3", "", "최근 발사"));
    if (!last) {
      record.appendChild(el("p", "", "이 칸에서 발사한 뒤 결과를 확인하세요."));
      return record;
    }
    const used = (last.multishot ? 1 : 0) + (last.pierce ? 2 : 0);
    record.appendChild(el("p", "", ["두 젬 없이 발사", bowLabels[1], bowLabels[2], "다중 사격 I + 관통 I"][used]));
    const readings = el("div", "bow-readings");
    for (const [label, value] of [
      ["발사", last.primary + last.extra + "발"],
      ["관통", last.pierces + "회"],
      ["적중", last.hits ? last.hits + "회" : "미확인"]
    ]) {
      const item = el("div");
      item.appendChild(el("span", "", label));
      item.appendChild(el("strong", "", value));
      readings.appendChild(item);
    }
    record.appendChild(readings);
    const extra = last.pending ? "추가 확인 중" : "추가 " + last.extra + "/" + last.plannedExtra + "발";
    const note = el("p", "bow-count", "기본 " + last.primary + "발");
    if (last.plannedExtra) note.appendChild(el("span", last.extra < last.plannedExtra ? "partial" : "", " · " + extra));
    record.appendChild(note);
    return record;
  }

  function bowComparison(slot, data, head) {
    const menu = slot.nativeAttack.comparison;
    const box = el("section", "bow-compare");
    box.setAttribute("aria-label", "활 보조 비교");
    box.tabIndex = -1;
    const status = nativeAttackStatus(slot);
    head.appendChild(el("div", "bow-state" + (status.warn ? " warn" : ""), status.text));
    const content = el("div", "bow-content");
    content.appendChild(head);
    const line = el("div", "bow-compare-head");
    line.appendChild(el("h3", "", "보조 젬 비교"));
    const names = ["둘 다 없음", bowLabels[1], bowLabels[2], "두 젬 모두"];
    line.appendChild(el("span", "", "현재 · " + names[menu.current]));
    content.appendChild(line);
    const choices = el("div", "bow-choices");
    choices.setAttribute("role", "group");
    choices.setAttribute("aria-label", "비교할 조합");
    content.appendChild(choices);
    const hint = el("p", "bow-hint");
    hint.setAttribute("role", "status");
    content.appendChild(hint);
    const table = el("table", "bow-diff");
    table.setAttribute("aria-label", "보조 효과 비교");
    content.appendChild(table);
    content.appendChild(el("p", "bow-footnote", "보조 젬 기준 · 패시브, 장비, 적 방어 제외"));
    box.appendChild(content);
    const apply = el("button", "bow-apply");
    apply.type = "button";
    box.appendChild(apply);

    const scale = value => "×" + Number(value.toFixed(3));
    const first = menu.options[menu.current];
    function select(i) {
      bowSelection = { revision: menu.revision, index: i };
      const next = menu.options[i];
      for (const button of choices.children) {
        const chosen = Number(button.dataset.option) === i;
        button.setAttribute("aria-pressed", String(chosen));
        button.tabIndex = chosen ? 0 : -1;
        button.disabled = Boolean(pendingBow);
      }
      table.textContent = "";
      const titles = table.createTHead().insertRow();
      for (const text of ["보조 효과", "현재", "선택 후"]) {
        const heading = el("th", "", text);
        heading.scope = "col";
        titles.appendChild(heading);
      }
      const body = table.createTBody();
      const diff = (label, read, format) => {
        const row = body.insertRow();
        const heading = el("th", "", label);
        heading.scope = "row";
        row.appendChild(heading);
        const before = read(first);
        const after = read(next);
        const current = row.insertCell();
        current.textContent = format(before);
        const result = row.insertCell();
        result.className = "bow-next";
        result.textContent = next.reason ? "—" : format(after);
        if (!next.reason && result.textContent !== current.textContent)
          result.dataset.change = before == null || after == null ? "swap" : after > before ? "up" : "down";
      };
      diff("발사 수", v => v.arrows, n => n + "발");
      diff("첫 대상 피해 · 한 발", v => v.first, scale);
      diff("한 발당 관통", v => v.pierces, n => n ? n + "회" : "없음");
      diff("관통 후 피해", v => v.pierces ? v.afterPierce : null, n => n == null ? "—" : scale(n));
      hint.textContent = next.reason || bowHints[i];
      hint.classList.toggle("warn", Boolean(next.reason));
      apply.disabled = Boolean(next.reason || data.uiBuildMismatch || pendingBow || i === menu.current);
      apply.textContent = pendingBow ? "결과 확인 중" : data.uiBuildMismatch ? "화면 판 불일치" :
        next.reason ? "적용 불가" : i === menu.current ? (i ? names[i] + " 연결됨" : "두 젬 모두 미연결") :
        i === 0 ? "비교 젬 빼기" :
        i === 3 ? "두 젬 함께 연결" : bowLabels[i] + " 적용";
    }
    for (const i of [1, 2, 3, 0]) {
      const b = el("button");
      b.type = "button";
      b.dataset.option = String(i);
      b.appendChild(bowMark(i));
      b.appendChild(el("span", "", bowLabels[i]));
      if (menu.options[i].reason) {
        b.className = "unavailable";
        b.title = menu.options[i].reason;
        b.setAttribute("aria-label", bowLabels[i] + " · " + b.title);
      }
      b.onclick = () => select(i);
      choices.appendChild(b);
    }
    choices.onkeydown = e => {
      if (e.isComposing || e.altKey || e.ctrlKey || e.metaKey || tabForKeyCode(e.code)) return;
      const step = { ArrowLeft: -1, ArrowRight: 1, ArrowUp: -1, ArrowDown: 1 }[e.key];
      if (!step || pendingBow) return;
      e.preventDefault();
      const buttons = Array.from(choices.children);
      const target = buttons[(buttons.indexOf(e.target) + step + buttons.length) % buttons.length];
      target.focus();
      target.click();
    };
    select(bowSelection?.revision === menu.revision ? bowSelection.index : menu.current);
    apply.onclick = () => {
      if (pendingBow || apply.disabled || !box.isConnected || bowSelection?.revision !== menu.revision) return;
      const selection = bowSelection.index;
      const reqId = window.poeNextReqId();
      pendingBow = { reqId, revision: menu.revision, slot: slot.slotIndex };
      // 다른 창으로 이동한 뒤 늦게 응답한 경우에는 초점을 가져오지 않는다.
      if (document.activeElement === apply) box.focus({ preventScroll: true });
      select(selection);
      sendSlotCommand({ op: "setBowSupports", slot: slot.slotIndex, reqId, selection, revision: menu.revision });
    };
    return box;
  }

  // 좁은 패널은 목록 옆에서 비교와 기록을 전환한다. 두 화면 모두 같은 칸과 견적을 유지한다.
  function bowViews(side, slot) {
    const nav = el("div", "bow-views");
    function choose(record) {
      bowView = { slot, record };
      side.classList.toggle("show-record", record);
      nav.firstElementChild.setAttribute("aria-pressed", String(!record));
      nav.lastElementChild.setAttribute("aria-pressed", String(record));
    }
    for (const label of ["보조 비교", "최근 발사 · 소켓"]) {
      const button = el("button", "", label);
      button.type = "button";
      button.onclick = () => choose(button === nav.lastElementChild);
      nav.appendChild(button);
    }
    choose(bowView?.slot === slot && bowView.record);
    return nav;
  }

  function renderSk2Detail(data) {
    const side = sk2SideEl;
    const slot = sk2Selected !== null ? (data.slots || [])[sk2Selected] : null;
    if (slot && slot.occupied && slot.gem) {
      const gem = slot.gem;
      const head = el("div", "sk2-side-head");
      head.appendChild(glyph(gemTone(gem.kind), "sk2-glyph-lg"));
      const t = el("div", "sk2-detail-title");
      const nm = el("h2", "sk2-side-title", gem.name);
      t.appendChild(nm);
      const kind = skillKindLabel(gem);
      t.appendChild(el("div", "sk2-sub", `칸 ${slot.slotIndex + 1} · ${kind}${!isNativeKind(gem.kind) ? ` · ${gemLevelLabel(gem)}` : ""}`));
      head.appendChild(t);
      const comparing = Boolean(slot.nativeAttack?.comparison);
      const scroll = el("div", "sk2-side-scroll");
      if (comparing) {
        side.classList.add("is-bow");
        side.appendChild(bowViews(side, slot.slotIndex));
        side.appendChild(bowComparison(slot, data, head));
        scroll.appendChild(bowRecord(slot.nativeAttack.lastShot));
        scroll.appendChild(el("h3", "bow-detail-label", "현재 연결"));
      } else side.appendChild(head);
      if (gem.help) {
        // 아래 수치는 보조·패시브까지 넣은 값이라, 설명의 숫자가 젬 기본값임을 알린다.
        const base = gem.kind !== "nativeAttack" && /\d/.test(gem.help) ? " 설명의 숫자는 젬 기본값입니다." : "";
        scroll.appendChild(el("p", "sk2-help sk2-help-main", gem.help + base));
      }
      scroll.appendChild(sk2DetailStats(slot, data));

      // 같은 공격을 여러 칸에 연결했을 때만 어느 칸이 맡을지 고른다. 하나뿐이면 그 칸이 늘 맡는다.
      if (slot.nativeAttack && slot.nativeAttack.input && (slot.nativeAttack.candidates > 1 || slot.nativeAttack.assigned)) {
        const na = slot.nativeAttack;
        const label = skillInputLabel(slot.gem, na.input);
        const line = el("div", "sk2-assign");
        line.appendChild(el("span", "sk2-assign-text", na.assigned
          ? `이 칸을 ${label}에 직접 배정했습니다.`
          : `배정할 수 있는 칸이 ${na.candidates}개입니다. 자동 배정은 ${na.input === "bowRelease" ? "현재 무기에 맞는 칸 중 " : ""}번호가 가장 낮은 칸을 사용합니다.`));
        const btn = el("button", "sk2-text-btn", na.assigned ? "자동으로" : "이 칸에 배정");
        btn.type = "button";
        btn.onclick = () => sendSlotCommand(na.assigned
          ? { op: "clearInput", reqId: window.poeNextReqId(), slot: slot.slotIndex, input: na.input }
          : { op: "assignInput", reqId: window.poeNextReqId(), slot: slot.slotIndex, input: na.input });
        line.appendChild(btn);
        if (na.comparison && !na.resolved) side.querySelector(".bow-content").insertBefore(line, head.nextSibling);
        else scroll.appendChild(line);
      }

      if (slot.meta || slot.buff) {
        const rt = el("div", "sk2-detail-runtime");
        rt.dataset.runtimeSlot = String(slot.slotIndex);
        fillSlotRuntime(rt, slot);
        scroll.appendChild(rt);
      }

      if (gem.socketCount > 0) {
        scroll.appendChild(el("div", "sk2-section-label", isMetaSlot(slot) ? "담긴 주문과 보조" : "보조 소켓"));
        const children = gem.socketedGems || [];
        for (let i = 0; i < gem.socketCount; ++i) {
          const child = children[i];
          const line = el("div", "sk2-socket-line");
          if (child) {
            line.appendChild(glyph(gemTone(child.kind), "sk2-glyph-sm"));
            const body = el("div", "sk2-socket-body");
            body.appendChild(el("span", "sk2-socket-name", child.kind === "nativeSpell" ? child.name : `${child.name} Lv.${child.level}`));
            if (child.kind === "nativeSpell") {
              const status = el("span", "sk2-socket-status");
              status.dataset.runtimeChild = `${slot.slotIndex}:${i}`;
              fillMetaChildStatus(status, slot, child, i);
              body.appendChild(status);
            } else if (child.hasTarget === false) {
              body.appendChild(el("span", "sk2-socket-status runtime-error", child.statusReason || "적용 대상 없음"));
            } else if (child.reason) {
              body.appendChild(el("span", "sk2-socket-status runtime-error", child.reason));
            }
            if (child.help) body.appendChild(el("span", "sk2-help", child.help));
            line.appendChild(body);
            const out = el("button", "sk2-text-btn", child.kind === "nativeSpell" ? "연결 해제" : "빼기");
            out.type = "button";
            out.title = child.kind === "nativeSpell"
              ? "원본 주문 연결만 풉니다. 돌려받는 젬은 없고, 언제든 다시 연결할 수 있습니다."
              : "보조 젬을 가방으로 돌려보냅니다.";
            const idx = i;
            out.onclick = () => sendSlotCommand({ op: "unsocket", reqId: window.poeNextReqId(), slot: slot.slotIndex, spellIdx: -1, socketIdx: idx });
            line.appendChild(out);
          } else {
            line.classList.add("is-empty");
            const add = el("button", "sk2-socket-add", isMetaSlot(slot) ? "+ 주문이나 보조 담기" : "+ 보조 젬 넣기");
            add.type = "button";
            add.onclick = () => openSk2Picker({ kind: "socket", slot: slot.slotIndex, meta: isMetaSlot(slot) }, data);
            line.appendChild(add);
            line.appendChild(el("span", "sk2-socket-index", `소켓 ${i + 1}`));
          }
          scroll.appendChild(line);
        }
      }
      side.appendChild(scroll);
    } else {
      const head = el("div", "sk2-side-head");
      head.appendChild(el("h2", "sk2-side-title", "스킬 칸"));
      side.appendChild(head);
      const scroll = el("div", "sk2-side-scroll");
      scroll.appendChild(el("p", "sk2-hint", "칸을 누르면 자세한 수치와 소켓이 여기에 보입니다. 빈 칸이나 빈 소켓(+)을 누르면 그 자리에 넣을 수 있는 젬과 주문이 나옵니다."));
      side.appendChild(scroll);
    }
    renderSk2Entry(data);
  }

  function renderSk2Entry(data) {
    const bar = el("div", "sk2-entry");
    const bag = el("button", "sk2-entry-btn");
    bag.type = "button";
    bag.appendChild(el("span", "", "가방의 젬"));
    bag.appendChild(el("span", "sk2-tab-count", String((data.inventory || []).length)));
    bag.onclick = () => { sk2Mode = "bag"; renderSkills2(data); };
    bar.appendChild(bag);
    // 미가공 젬이 없으면 들어갈 곳도 없으므로 입구를 그리지 않는다(U3).
    const uncutCount = (data.uncutGems || []).reduce((sum, s) => sum + (Number(s.count) || 0), 0);
    if (uncutCount > 0) {
      const uncut = el("button", "sk2-entry-btn has-items");
      uncut.type = "button";
      uncut.appendChild(el("span", "", "미가공 젬"));
      uncut.appendChild(el("span", "sk2-tab-count", String(uncutCount)));
      uncut.onclick = () => { sk2Mode = "uncut"; renderSkills2(data); };
      bar.appendChild(uncut);
    }
    sk2SideEl.appendChild(bar);
    const stats = el("div", "sk2-stats");
    stats.appendChild(el("div", "sk2-section-label", "능력치"));
    const grid = el("div", "sk2-kv sk2-kv-stats");
    renderStats(data, grid);
    stats.appendChild(grid);
    const scroll = sk2SideEl.classList.contains("is-bow") && sk2SideEl.querySelector(".sk2-side-scroll");
    (scroll || sk2SideEl).appendChild(stats);
  }

  function sk2BackHead(title, data) {
    const head = el("div", "sk2-side-head");
    head.appendChild(el("h2", "sk2-side-title", title));
    const back = el("button", "sk2-icon-btn sk2-close", "×");
    back.type = "button";
    back.setAttribute("aria-label", "닫기");
    back.onclick = () => { sk2Mode = "detail"; renderSkills2(data); };
    head.appendChild(back);
    sk2SideEl.appendChild(head);
  }

  function renderSk2Bag(data) {
    sk2BackHead("가방의 젬", data);
    const list = el("div", "sk2-pick-list");
    const items = data.inventory || [];
    if (items.length === 0) {
      list.appendChild(el("div", "sk2-empty-note", "가방에 젬이 없습니다. 미가공 젬을 새기면 생깁니다."));
    }
    for (const item of items) {
      const node = pickerItemButton({
        tone: gemTone(item.kind), name: item.name, level: item.tracked ? gemLevelLabel(item) : "",
        tags: [skillKindLabel(item)], help: item.help, ok: true,
        right: item.tracked ? "보관" : `×${item.count}`, onPick: () => {}
      });
      node.classList.add("is-static");
      node.disabled = true;
      if (item.reason) node.appendChild(el("span", "sk2-pick-reason", item.reason));
      list.appendChild(node);
    }
    sk2SideEl.appendChild(list);
    sk2SideEl.appendChild(el("div", "sk2-side-foot", "넣으려면 왼쪽 칸의 빈 자리(+)를 누르세요."));
  }

  // 미가공 젬 화면은 기존 새기기·레벨 올리기 블록을 그대로 옮겨 쓴다(renderUncut).
  let uncutHome = null;
  function renderSk2Uncut(data) {
    sk2BackHead("미가공 젬", data);
    if (uncutBlock) {
      if (!uncutHome) uncutHome = { parent: uncutBlock.parentNode, next: uncutBlock.nextSibling };
      uncutBlock.classList.add("sk2-uncut");
      sk2SideEl.appendChild(uncutBlock);
      renderUncut(data);
      uncutBlock.classList.remove("hidden");
      const head = uncutBlock.querySelector(".section-head");
      if (head) head.classList.add("hidden");
    }
  }

  function restoreUncutHome() {
    if (uncutHome && uncutBlock && uncutBlock.parentNode !== uncutHome.parent) {
      uncutHome.parent.insertBefore(uncutBlock, uncutHome.next);
      uncutBlock.classList.remove("sk2-uncut");
      const head = uncutBlock.querySelector(".section-head");
      if (head) head.classList.remove("hidden");
    }
  }

  // 전직 스킬은 칸·가방과 수명이 다르다. 서버가 보낸 현재 목록에서 고유 ID로만 다시 찾는다.
  function grantText(value) {
    return String(value || "").replace(/\[[^\[\]\r\n|]+\|([^\[\]\r\n]+)\]/g, "$1");
  }

  function grantActivation(skill) {
    return { manual: "수동", builtIn: "자동", persistent: "지속" }[skill.activation] || "미확인";
  }

  function grantReason(skill) {
    return grantText(skill.reason) || "이 스킬은 아직 사용할 수 없습니다.";
  }

  function grantToggleSource(skill) {
    if (skill.ready !== true || skill.activation !== "persistent" || skill.reservation !== 0 ||
        typeof skill.enabled !== "boolean" || skill.sources?.length !== 1) return null;
    const source = skill.sources[0];
    return Number.isSafeInteger(source?.nodeId) && source.nodeId > 0 &&
      Number.isSafeInteger(source.effectId) && source.effectId > 0 ? source : null;
  }

  function grantStatus(skill) {
    return skill.enabled ? "켜짐" : "꺼짐";
  }

  function renderSk2Grants(data) {
    const grants = Array.isArray(data.grantedSkills) ? data.grantedSkills : [];
    const selected = sk2Mode === "grant" && grants.find((entry) => entry.id === sk2GrantId);
    if (!selected) {
      sk2GrantId = null;
      if (sk2Mode === "grant") sk2Mode = "detail";
    }
    const scroll = sk2GrantList.scrollTop;
    sk2Grants.classList.toggle("hidden", !grants.length);
    sk2GrantCount.textContent = String(grants.length);
    sk2GrantList.textContent = "";
    for (const skill of grants) {
      const row = el("button", "sk2-grant-row");
      row.type = "button";
      row.setAttribute("aria-controls", "sk2-side");
      row.setAttribute("aria-pressed", String(skill === selected));
      row.appendChild(el("span", "sk2-grant-name", grantText(skill.name)));
      row.appendChild(el("span", "sk2-grant-level", `Lv.${skill.level}`));
      const state = grantToggleSource(skill) ? ` · ${grantStatus(skill)}` : "";
      row.appendChild(el("span", "sk2-grant-type", grantActivation(skill) + state));
      row.appendChild(el("span", "sk2-grant-more", "상세 ›"));
      if (!skill.ready) row.appendChild(el("span", "sk2-grant-reason", `준비 중 · ${grantReason(skill)}`));
      row.onclick = () => {
        sk2GrantId = skill.id;
        sk2Mode = "grant";
        sk2Picker = null;
        renderSkills2(data);
      };
      sk2GrantList.appendChild(row);
    }
    sk2GrantList.scrollTop = scroll;
    return selected;
  }

  function renderSk2GrantDetail(data, skill, scrollTop) {
    sk2BackHead(grantText(skill.name), data);
    const scroll = el("div", "sk2-side-scroll sk2-grant-detail");
    scroll.dataset.skillId = skill.id;
    scroll.appendChild(el("div", "sk2-grant-summary", `전직 스킬 · ${grantActivation(skill)} · Lv.${skill.level}`));
    const source = grantToggleSource(skill);
    if (!skill.ready) {
      scroll.appendChild(el("p", "sk2-grant-reason", `준비 중 · ${grantReason(skill)}`));
    } else if (source) {
      const actions = el("div", "sk2-grant-actions");
      const state = el("span", "", `현재 상태 · ${grantStatus(skill)}`);
      state.id = "sk2-grant-enabled";
      const action = skill.enabled ? "끄기" : "켜기";
      const toggle = el("button", "sk2-grant-toggle", action);
      toggle.type = "button";
      toggle.setAttribute("aria-label", `${grantText(skill.name)} ${action}`);
      toggle.setAttribute("aria-describedby", state.id);
      toggle.onclick = () => {
        if (!toggle.isConnected || toggle.disabled || activeTab !== "skills" || lastPanelData !== data) return;
        // 확인된 서버 상태만 표시한다. 다음 패널 갱신 전 같은 버튼을 다시 누르지 못하게 한다.
        toggle.disabled = true;
        sendCommand({ op: "treeToggleGrantedSkill", reqId: window.poeNextReqId(),
          nodeId: source.nodeId, effectId: source.effectId, enabled: !skill.enabled, expectedEnabled: skill.enabled });
      };
      actions.append(state, toggle);
      scroll.appendChild(actions);
    }
    if (skill.description) scroll.appendChild(el("p", "sk2-grant-description", grantText(skill.description)));

    const grid = el("div", "sk2-kv");
    const add = (label, text) => {
      grid.appendChild(el("span", "sk2-kv-k", label));
      grid.appendChild(el("span", "sk2-kv-v", text));
    };
    const resources = { Mana: "마나", Life: "생명력", ES: "에너지 보호막", Ward: "룬 수호",
      ManaFlask: "마나 플라스크 충전" };
    for (const cost of skill.costs || []) {
      const name = resources[cost.resource] || cost.resource;
      const value = Number(cost.amount).toLocaleString("ko-KR", { maximumFractionDigits: 3 });
      add(cost.perSecond ? "초당 비용" : "사용 비용", `${name} ${value}${cost.percent ? "%" : ""}`);
    }
    if (skill.reservation > 0) add("정신력 예약", skill.reservation);
    if (skill.cooldownMs > 0) add("재사용 대기시간", `${skill.cooldownMs / 1000}초`);
    if (skill.storedUses > 0) add("저장 가능 횟수", `${skill.storedUses}회`);
    add("소켓 수", `${skill.sockets}개 · 장착 미지원`);
    scroll.appendChild(grid);
    scroll.appendChild(el("h3", "sk2-grant-sources", "부여한 전직 효과"));
    for (const { nodeId, effectId } of skill.sources || []) {
      const parent = window.poeTreeModule?.rules?.nodeById.get(nodeId);
      const effect = parent?.choiceEffects?.find((entry) => entry.effectId === effectId);
      const names = new Set([parent?.nameKo || parent?.name, effect?.nameKo || effect?.name].filter(Boolean));
      if (names.size) scroll.appendChild(el("div", "sk2-grant-source", grantText([...names].join(" · "))));
      scroll.appendChild(el("div", "sk2-grant-source-id",
        nodeId === effectId ? `노드 #${nodeId}` : `노드 #${nodeId} · 효과 #${effectId}`));
    }
    sk2SideEl.appendChild(scroll);
    scroll.scrollTop = scrollTop;
  }

  const starterText = {
    "sup.Multishot1": ["넓게 퍼지는 사격", "투사체가 두 발 늘어납니다. 한 발의 피해와 스킬 속도는 줄어듭니다."],
    "sup.Pierce1": ["일렬로 선 적", "투사체가 적 하나를 뚫고 나갑니다. 관통한 뒤에는 피해가 줄어듭니다."],
    "sup.Aftershock1": ["같은 자리에 한 번 더", "강공격이 적중하면 일정 확률로 잠시 뒤 그 자리가 다시 폭발합니다."],
    "sup.FistOfWar1": ["기다렸다가 강한 일격", "조상의 힘이 준비되면 다음 강공격의 피해와 범위가 커집니다."],
    "sup.RapidCasting1": ["짧은 시전 준비", "주문을 더 빨리 시전합니다. 연속으로 쓰면 매지카도 더 빠르게 소모됩니다."],
    "gem.Spark": ["무기 없이 시작", "땅을 따라 퍼지는 전기불꽃을 직접 시전합니다. 장착한 뒤 다음 선택에서 보조 젬을 더할 수 있습니다."],
  };

  function starterMark(id) {
    if (id === "sup.Multishot1" || id === "sup.Pierce1") return bowMark(id === "sup.Multishot1" ? 1 : 2);
    const svg = document.createElementNS(SVG_NS, "svg");
    svg.setAttribute("viewBox", "0 0 96 72");
    svg.setAttribute("aria-hidden", "true");
    const draw = (d, style) => {
      const path = document.createElementNS(SVG_NS, "path");
      path.setAttribute("d", d);
      path.setAttribute("class", style);
      svg.appendChild(path);
    };
    draw("M19 36a29 29 0 1 0 58 0a29 29 0 1 0-58 0M15 36h8M73 36h8M48 3v7M48 62v7", "orbit");
    if (id === "sup.FistOfWar1") {
      draw("M48 5 69 19 65 40 48 63 31 40 27 19ZM27 19 48 30 69 19M48 30V63", "plane");
      draw("M17 28 23 46 42 62M79 28 73 46 54 62M36 21l12-9 12 9-12 5Z", "flight");
    } else if (id === "sup.Aftershock1") {
      draw("M6 46 30 39 47 52 65 39 90 46 48 64ZM26 48l22 10 22-10", "plane");
      draw("M48 8V42M19 21l19 20M77 21 58 41M32 12l10 22M64 12 54 34", "flight");
      draw("M48 51 40 35 48 40 56 35Z", "tip");
    } else {
      draw("M48 8 54 30 77 36 54 42 48 64 42 42 19 36 42 30Z", "plane");
      if (id === "gem.Spark") draw("M54 4 35 38 47 37 39 68 63 31 51 32Z", "tip");
      else draw("M6 36C27 11 55 9 76 21M90 36C69 61 41 63 20 51M64 9 76 21 61 23M32 63 20 51 35 49", "flight");
    }
    return svg;
  }

  let starterSeen = false;
  let starterPick = null;
  let starterPending = null;
  let starterError = "";
  let starterFocus = false;
  let starterAll = false;
  const starterEntry = document.getElementById("starter-entry");

  function starterButton(parent, cls, label, handle) {
    const button = el("button", cls, label);
    button.type = "button";
    button.onclick = handle;
    parent.appendChild(button);
    return button;
  }

  function chooseStarter(data, option, link) {
    starterPick = { option, link };
    starterError = "";
    starterFocus = true;
    sk2Mode = "starter";
    sk2Picker = null;
    renderSkills2(data);
  }

  function starterState(data) {
    if (!starterEntry) return;
    const model = data.starter;
    const received = model?.received || [];
    const mostRecent = received[received.length - 1];
    const links = model?.links || [];
    const choices = model?.options || [];
    const available = Boolean(model && !data.uiBuildMismatch && (model.next || links.length));
    starterEntry.classList.toggle("hidden", !available);
    starterEntry.onclick = null;
    if (available) {
      starterEntry.textContent = model.next ? (model.next === 1 ? "첫 젬 선택" : "두 번째 젬 선택") : "받은 젬 연결";
      starterEntry.onclick = () => chooseStarter(data, choices[0] || links[0], !choices.length && links.length > 0);
    }
    if (starterPending) {
      const { option, link } = starterPending;
      const claimed = !link && mostRecent?.id === option.id;
      const slot = data.slots?.[option.slot]?.gem;
      const linked = link && slot && (slot.gemId === option.id ||
        (slot.gemId === option.binding && slot.socketedGems?.some(g => g.gemId === option.id)));
      if (claimed || linked) {
        starterPending = null;
        if (sk2Mode === "starter") {
          starterFocus = true;
          if (linked) {
            sk2Selected = option.slot;
            sk2Mode = "detail";
            starterPick = null;
          } else {
            const mine = links.filter(o => o.id === option.id);
            starterPick = { option: mine.find(o => o.binding === option.binding) || mine[0] || option, link: true };
          }
        }
      }
    }
    if (!starterSeen && activeTab === "skills" && model && !data.uiBuildMismatch) {
      starterSeen = true;
      if ((model.next || links.length) && sk2Mode === "detail") {
        sk2Mode = "starter";
        starterPick = { option: choices[0] || links[0], link: !choices.length && links.length > 0 };
        starterFocus = true;
      }
    }
    if (!model || data.uiBuildMismatch || (!available && !starterPick?.link)) {
      if (sk2Mode === "starter") sk2Mode = "detail";
      starterPick = null;
    }
    tabPanelSkills2.classList.toggle("starter-open", sk2Mode === "starter");
  }

  function renderStarter(data) {
    const model = data.starter;
    const linking = !!starterPick?.link;
    const list = linking ? model.links : model.options;
    const wanted = starterPick?.option;
    const item = list.find(o => o.revision === wanted?.revision) ||
      list.find(o => o.binding === wanted?.binding && o.id === wanted?.id) ||
      (linking && wanted ? list.find(o => o.id === wanted.id) : list[0]);
    const busy = !!starterPending;
    const side = sk2SideEl;
    const nav = el("div", "start-nav");
    const main = el("div", "start-main");
    side.append(nav, main);
    nav.appendChild(el("div", "start-kicker", "시작 젬   /   " + model.received.length + "개 수령"));
    nav.appendChild(el("h2", "start-title", linking ? "받은 젬 연결" : model.next === 2 ? "두 번째 젬 선택" : "첫 젬 선택"));
    nav.appendChild(el("p", "start-note", linking ? "연결을 미뤄도 젬은 가방에 남습니다." :
      model.next === 2 ? "처음 받은 젬과 다른 종류를 하나 고르세요." :
      "원하는 기술에 쓸 젬 하나를 무료로 받습니다."));
    const routes = el("div", "start-routes");
    nav.appendChild(routes);
    const targets = [...new Map(list.map(o => [o.binding, o])).values()];
    if (targets.findIndex(o => o.binding === item?.binding) >= 3) starterAll = true;
    for (const target of starterAll ? targets : targets.slice(0, 3)) {
      const selected = target.binding === item?.binding;
      const btn = starterButton(routes, "start-route", "", () =>
        chooseStarter(data, list.find(o => o.binding === target.binding), linking));
      btn.disabled = busy;
      btn.setAttribute("aria-pressed", String(selected));
      const kind = target.binding === "attack:Bow" ? "활" : target.binding === "attack:MeleeSlam" ? "근접" : "주문";
      btn.append(el("small", "", kind), el("strong", "", target.target));
    }
    if (targets.length > 3 && !starterAll) {
      starterButton(routes, "start-all", "전체 보기 · " + targets.length, () => {
        starterAll = true;
        renderSkills2(data);
        sk2SideEl.querySelectorAll(".start-route")[3]?.focus();
      });
    }
    if (!targets.length) routes.appendChild(el("p", "start-note", "지금 연결할 기술이 없습니다."));
    if (linking && model.next) {
      starterButton(nav, "start-swap", "두 번째 젬 선택으로 →", () => chooseStarter(data, model.options[0], false)).disabled = busy;
    } else if (!linking && model.links.length) {
      starterButton(nav, "start-swap", "받은 젬 연결로 →", () => chooseStarter(data, model.links[0], true)).disabled = busy;
    }
    const header = el("div", "start-head");
    const body = el("div", "start-body");
    const footer = el("div", "start-foot");
    main.append(header, body, footer);
    header.appendChild(el("h3", "", item ? item.target : linking ? "받은 젬은 가방에서 확인하세요" : "선택 기회가 남아 있습니다"));
    if (item) header.appendChild(el("span", "", "칸 " + (item.slot + 1) + (item.newSlot ? " · 빈 칸" : " · 연결 중")));
    const grid = el("div", "start-gems");
    body.appendChild(grid);
    const candidates = list.filter(o => o.binding === item?.binding);
    for (const candidate of candidates) {
      const selected = candidate === item;
      const info = starterText[candidate.id];
      const btn = starterButton(grid, "start-gem", "", () => {
        if (!selected) chooseStarter(data, candidate, linking);
      });
      btn.disabled = busy;
      btn.dataset.gem = candidate.id;
      btn.tabIndex = selected ? 0 : -1;
      btn.setAttribute("aria-pressed", String(selected));
      btn.append(starterMark(candidate.id), el("strong", "", candidate.name), el("span", "", info?.[0] || ""));
      btn.onkeydown = (e) => {
        if (tabForKeyCode(e.code) || e.altKey || e.ctrlKey || e.metaKey || busy) return;
        const step = { ArrowLeft:-1, ArrowUp:-1, ArrowRight:1, ArrowDown:1 }[e.key];
        if (!step) return;
        e.preventDefault();
        chooseStarter(data, candidates[(candidates.indexOf(candidate) + step + candidates.length) % candidates.length], linking);
      };
    }
    const detail = el("div", "start-detail");
    body.appendChild(detail);
    if (item) {
      detail.appendChild(el("p", "start-effect", linking ?
        (item.newSlot ? "빈 칸에 " + item.target + " 기술을 연결합니다." : "현재 연결을 유지하고 남은 소켓에 추가합니다.") :
        item.help || starterText[item.id]?.[1] || ""));
    } else {
      detail.appendChild(el("p", "start-effect", "활이나 근접 무기를 장착하거나 호환되는 투사체 주문을 익히세요. 스킬 칸과 보조 소켓에 빈자리가 있는지도 확인하세요."));
    }
    const progress = model.received.map(g => g.name + (g.inBag ? " · 가방" : " · 수령 완료"));
    if (model.received.length < 2) progress.push(data.exileLevel >= 2 ?
      (model.next === 1 ? "첫 수령 후 두 번째 선택 가능" : "두 번째 선택 가능") : "유배자 2레벨에 두 번째 선택");
    detail.appendChild(el("p", "start-progress", progress.join("     /     ")));
    if (starterError) detail.appendChild(el("p", "start-error", starterError)).role = "alert";
    const later = starterButton(footer, "sk2-close start-later", "나중에", () => {
      starterPick = null;
      starterError = "";
      sk2Mode = "detail";
      renderSkills2(data);
      if (starterEntry) starterEntry.focus();
    });
    const label = linking ? (item?.newSlot ? "빈 칸에 연결" : "소켓에 추가") : "가방에 받기";
    const action = starterButton(footer, "start-action", busy ? "확인 중" : label, () => {
      if (!item || starterPending || !action.isConnected) return;
      const op = linking ? "linkStarter" : "claimStarter";
      const reqId = window.poeNextReqId();
      starterPending = { option: item, link: linking, op, reqId };
      starterError = "";
      action.disabled = true;
      action.textContent = "확인 중";
      sendCommand({ op, reqId, revision: item.revision, ownerFormId: item.ownerFormId, uniqueId: item.uniqueId });
    });
    action.disabled = !item || busy;
    footer.appendChild(later);
    if (starterFocus && activeTab === "skills") {
      starterFocus = false;
      const selected = grid.querySelector('[aria-pressed="true"]');
      (selected || later).focus({ preventScroll: true });
      routes.querySelector('[aria-pressed="true"]')?.scrollIntoView({ block:"nearest", inline:"nearest" });
    }
  }

  function renderSkills2(data) {
    if (!tabPanelSkills2 || !data) return;
    if (sk2Mode === "starter" && document.activeElement?.classList?.contains("start-gem")) starterFocus = true;
    starterState(data);
    const slots = data.slots || [];
    if (sk2Selected !== null && !(slots[sk2Selected] && slots[sk2Selected].occupied)) sk2Selected = null;
    if (sk2Selected === null && sk2Mode === "detail") {
      const current = slots.find(s => s.nativeAttack?.resolved && !s.nativeAttack.weaponMismatch && s.nativeAttack.comparison);
      if (current) sk2Selected = current.slotIndex;
    }
    if (pendingBow && !slots.some(s => s.nativeAttack?.comparison?.revision === pendingBow.revision)) pendingBow = null;
    if (sk2Picker) {
      const target = slots[sk2Picker.slot];
      const stillValid = sk2Picker.kind === "equip"
        ? target && !target.occupied
        : target && target.occupied && target.gem && (target.gem.socketedGems || []).length < target.gem.socketCount;
      if (!stillValid) {
        sk2Picker = null;
        if (sk2Mode === "picker") sk2Mode = "detail";
      }
    }
    if (sk2Mode !== "uncut") restoreUncutHome();
    renderSk2Spirit(data);
    const grant = renderSk2Grants(data);
    const previous = grant && sk2SideEl.querySelector(".sk2-grant-detail");
    const scrollTop = previous && previous.dataset.skillId === grant.id ? previous.scrollTop : 0;
    const sameSlot = sk2SideEl.dataset.slot === String(sk2Selected);
    const sideScroll = sameSlot && sk2SideEl.classList.contains("is-bow") && sk2SideEl.querySelector(".sk2-side-scroll");
    const bowScrollTop = sideScroll ? sideScroll.scrollTop : 0;
    const restoreChoice = sameSlot && sk2SideEl.querySelector(".bow-compare")?.contains(document.activeElement);
    const listScroll = sk2Rows.scrollTop;
    tabPanelSkills2.classList.toggle("has-bow", slots.some(s => s.nativeAttack?.comparison));
    sk2Rows.textContent = "";
    for (const slot of slots) sk2Rows.appendChild(sk2Row(slot, data));
    sk2Rows.scrollTop = listScroll;
    sk2SideEl.textContent = "";
    sk2SideEl.dataset.slot = String(sk2Selected);
    sk2SideEl.className = `sk2-side mode-${sk2Mode}`;
    if (sk2Mode === "starter") renderStarter(data);
    else if (grant) renderSk2GrantDetail(data, grant, scrollTop);
    else if (sk2Mode === "picker" && sk2Picker) renderSk2Picker(data);
    else if (sk2Mode === "bag") renderSk2Bag(data);
    else if (sk2Mode === "uncut") renderSk2Uncut(data);
    else renderSk2Detail(data);
    if (sk2SideEl.classList.contains("is-bow")) {
      if (bowScrollTop) sk2SideEl.querySelector(".sk2-side-scroll").scrollTop = bowScrollTop;
      if (restoreChoice) sk2SideEl.querySelector(".bow-choices [aria-pressed=true]")?.focus({ preventScroll: true });
    }
  }

  function renderStats(data, target) {
    const statsTarget = target || statsGrid;
    if (!target) statsGrid.textContent = "";
    const s = data.stats;
    if (!s) return;
    const rows = [
      ["힘 / 민첩 / 지능", `${s.str} / ${s.dex} / ${s.intel}`],
      ["PoE 생명력", s.poeMaxLife],
      ...(Number.isFinite(s.poeOverflowLife)
        ? [["풍요 · 초과 생명력", `${s.poeOverflowLife} / ${Math.round(s.poeMaxLife * 0.5)}`]] : []),
      ["PoE 마나", s.poeMaxMana],
      ["정신력 (예약/최대)", `${s.spiritReserved ?? 0} / ${s.spiritMax ?? 100}`],
      ...(s.stunThreshold != null ? [["기절 한계치", s.stunThreshold], ["물리 가시 피해", s.physicalThorns]] : []),
      ...(s.maxWard != null ? [["룬 수호", s.maxWard > 0 ? s.ward + " / " + s.maxWard : "갑옷 방어 수치 필요"]] : []),
      ...(s.leylineMore > 0 ? [["지맥 피해 증폭", s.leylineMore + "%"]] : []),
      ...(s.purpleFlames > 0 ? [["보라색 화염", s.purpleFlames + "중첩 · 카오스 +" + s.flameChaos + "%"]] : []),
      ...(s.maxRage > 0 ? [["격노", `${s.rage} / ${s.maxRage}`]] : []),
      ...(Array.isArray(s.maxCharges)
        ? [["충전 (인내 / 격분 / 권능)", s.maxCharges.map((max, i) => `${s.charges[i]}/${max}`).join(" · ")]] : []),
      ...(s.attackLeech?.some((value) => value > 0)
        ? [["공격 흡수 (생명력 / 마나)", s.attackLeech.map((value) => `${Number(value.toFixed(1))}%`).join(" / ")]] : []),
      ...(s.lifePerHit > 0 ? [["공격 적중 시 생명력", s.lifePerHit]] : []),
      ["에너지 실드", `${s.esCurrent} / ${s.esMax}`],
      ["용암 방패 보호막", `${s.guardShield ?? 0} / ${s.guardMax ?? 0}`],
      ["방어도 / 회피", `${s.armour} / ${s.evasion}`],
      ["물리 / 원소 피해 감소", `${s.physDR}% / ${s.elemDR}%`],
      ["화염 / 냉기 저항", `${s.fireResist}% (${s.maxFireResist ?? 75}%) / ${s.coldResist}% (${s.maxColdResist ?? 75}%)`],
      ["번개 / 카오스 저항", `${s.lightningResist}% (${s.maxLightningResist ?? 75}%) / ${s.chaosResist}% (${s.maxChaosResist ?? 75}%)`]
    ];
    for (const [k, v] of rows) {
      if (target) {
        // 결정 308: 세대 1 오른쪽 열의 능력치는 열 맞춤 2칸 격자로 그린다(용암 방패는 세대 1에 없음).
        if (k === "용암 방패 보호막") continue;
        statsTarget.appendChild(el("span", "sk2-kv-k", k));
        statsTarget.appendChild(el("span", "sk2-kv-v", v));
        continue;
      }
      const row = el("div", "stat-row");
      row.appendChild(el("span", "stat-k", k));
      row.appendChild(el("span", "stat-v", v));
      statsGrid.appendChild(row);
    }
  }

  // 결정 308: 알림은 패널 위에 떠서 레이아웃을 밀지 않는다. 성공은 잠깐 보이고 사라지며,
  // 오류는 다음 조작이나 탭 이동 때까지 남는다. 세대 1 스킬 탭의 칸 조작 오류는 그 칸 행에도 붙인다.
  function hideToast() {
    if (toastTimer) {
      clearTimeout(toastTimer);
      toastTimer = 0;
    }
    panelToast.classList.add("hidden");
  }

  // fromServer: 게임이 보낸 명령 응답(poeToast)일 때만 참. 화면 안에서 난 오류(패널 갱신 오류,
  // 트리의 확인 안내 등)는 마지막 칸 명령과 상관없으므로 칸에 붙이지 않는다.
  // detail: 게임 응답의 원본(op·reqId와 명령별 결과 정보). 없을 수 있다.
  function showToast(ok, message, fromServer, detail) {
    if (toastTimer) {
      clearTimeout(toastTimer);
      toastTimer = 0;
    }
    panelToast.textContent = message || "";
    panelToast.className = `panel-toast ${ok ? "ok" : "err"}`;
    if (fromServer && (detail?.op === "claimStarter" || detail?.op === "linkStarter")) {
      if (ok) panelToast.classList.add("hidden");
      if (!ok && starterPending?.reqId === detail.reqId && starterPending?.op === detail.op) {
        starterPending = null;
        starterError = message;
        if (sk2Mode === "starter" && lastPanelData) {
          panelToast.classList.add("hidden");
          renderSkills2(lastPanelData);
        }
      }
    }
    // 활 비교가 열린 칸은 갱신된 조합과 버튼 자체가 결과를 표시한다.
    if (ok && activeTab === "skills" && detail?.op === "setBowSupports" && isSlotCommandReply(detail) &&
        lastCommandSlot?.slot === sk2Selected && sk2SideEl.querySelector(".bow-apply")?.offsetWidth) {
      panelToast.classList.add("hidden");
    }
    if (fromServer && activeTab === "tree" && window.poeTreeModule?.onJewelReply?.(ok, message, detail)) {
      panelToast.classList.add("hidden");
    }
    if (!message) {
      panelToast.classList.add("hidden");
      return;
    }
    if (ok) {
      toastTimer = setTimeout(() => {
        toastTimer = 0;
        panelToast.classList.add("hidden");
      }, 2600);
    }
    if (fromServer && pendingBow && detail?.op === "setBowSupports" && detail.reqId === pendingBow.reqId && !ok) {
      pendingBow = null;
      bowSelection = null;
      if (lastPanelData && skillsGen1) renderSkills2(lastPanelData);
    }
    // 다른 명령(예: 장비 탭에서 늦게 온 감정 응답)의 응답은 칸 명령 기록을 건드리지 않는다.
    if (fromServer && skillsGen1 && activeTab === "skills" && lastPanelData && isSlotCommandReply(detail)) {
      const slotIndex = lastCommandSlot ? lastCommandSlot.slot : null;
      lastCommandSlot = null;
      const hadError = sk2SlotError !== null;
      sk2SlotError = !ok && Number.isInteger(slotIndex) ? { slot: slotIndex, message } : null;
      if (hadError || sk2SlotError) renderSkills2(lastPanelData);
      // 칸 행에 실제로 붙은 오류만 떠 있는 알림을 거둔다. 붙지 못했으면(칸이 사라짐 등) 알림으로 남긴다.
      if (sk2SlotError && sk2Rows.querySelector(".sk2-row-error")) panelToast.classList.add("hidden");
    }
    // 감정 장비 탭: 감정 거절은 누른 토큰 행 옆에 붙이고, 실제로 붙었으면 떠 있는 알림은 거둔다.
    if (fromServer && activeTab === "gear" && window.poeGearModule &&
        typeof window.poeGearModule.onServerToast === "function") {
      if (window.poeGearModule.onServerToast(ok, message, detail)) panelToast.classList.add("hidden");
    }
  }
  window.poeShowToast = showToast;

  btnClose.onclick = () => sendCommand({ op: "close" });

  // ---- 설정 메뉴와 안전 제거 정리 확인 창(결정 308 U7) ----
  const btnSettings = document.getElementById("btn-settings");
  const settingsMenu = document.getElementById("settings-menu");
  const settingsUninstall = document.getElementById("settings-uninstall");
  const settingsUninstallState = document.getElementById("settings-uninstall-state");
  const uninstallModal = document.getElementById("uninstall-modal");
  const uninstallRemaining = document.getElementById("uninstall-remaining");
  const uninstallBlocked = document.getElementById("uninstall-blocked");
  const uninstallCheck = document.getElementById("uninstall-confirm-check");
  const uninstallCancel = document.getElementById("uninstall-cancel");
  const uninstallRun = document.getElementById("uninstall-run");

  function uninstallState(data) {
    const maps = (data && data.maps) || {};
    const remaining = maps.uninstallCleanupRemaining || null;
    return {
      armed: Boolean(maps.uninstallCleanupArmed),
      remaining,
      blocked: Boolean(maps.travelInProgress || maps.inPackCell),
      known: Boolean(data && data.maps),
    };
  }

  function renderSettingsState(data) {
    const st = uninstallState(data);
    settingsUninstallState.classList.toggle("is-warn", st.armed || Boolean(st.remaining));
    settingsUninstallState.textContent = st.armed ? "정리 완료 · 저장하고 게임을 끈 뒤 모드를 지우세요"
      : st.remaining ? "정리가 끝나지 않았습니다 · 다시 실행할 수 있습니다"
        : "모드를 지우기 전에 한 번 실행합니다";
    if (!uninstallModal.classList.contains("hidden")) renderUninstallModal(data);
  }

  function renderUninstallModal(data) {
    const st = uninstallState(data);
    uninstallRemaining.classList.toggle("hidden", !st.remaining || st.armed);
    uninstallRemaining.textContent = st.remaining
      ? `앞선 정리가 끝나지 않았습니다. 아직 남은 것: 젬 ${st.remaining.gems}개 · 주얼 ${st.remaining.jewels}개 · 참 ${st.remaining.charms}개`
      : "";
    const blockedText = !st.known ? "상태를 불러오는 중입니다."
      : st.armed ? "이미 정리했습니다. 지금 저장하고 게임을 끈 뒤 모드를 지우세요."
        : st.blocked ? "이동을 마치고 지도 밖에서 실행하세요." : "";
    uninstallBlocked.classList.toggle("hidden", !blockedText);
    uninstallBlocked.textContent = blockedText;
    const canRun = st.known && !st.armed && !st.blocked;
    uninstallCheck.disabled = !canRun;
    if (!canRun) uninstallCheck.checked = false;
    uninstallRun.textContent = st.remaining ? "다시 정리" : "정리 실행";
    uninstallRun.disabled = !canRun || !uninstallCheck.checked;
  }

  // 단축키는 게임 안에서 바꿀 수 있으므로 탭에 붙는 키 이름을 자료에서 받는다(결정 556).
  const settingsWhere = document.getElementById("settings-where");
  function renderKeyLabels(data) {
    const labels = (data.hudLayout && data.hudLayout.keyLabels) || {};
    for (const [tab, node] of Object.entries(TAB_BUTTONS)) {
      node.querySelector(".tab-key").textContent = labels[tab] || "";
    }
    settingsWhere.textContent = data.settingsMenuInstalled
      ? "SKSE Menu Framework 메뉴(처음 키 F1)의 Skyrim PoE에서 바꿉니다"
      : "SkyrimPoE.ini에서 바꿉니다. SKSE Menu Framework를 설치하면 게임 안에서 바꿀 수 있습니다";
  }

  function setSettingsMenuOpen(open) {
    settingsMenu.classList.toggle("hidden", !open);
    btnSettings.setAttribute("aria-expanded", open ? "true" : "false");
  }

  function openUninstallModal() {
    setSettingsMenuOpen(false);
    uninstallCheck.checked = false;
    uninstallModal.classList.remove("hidden");
    renderUninstallModal(lastPanelData);
    // 기본은 '취소'. Enter를 눌러도 실행되지 않는다.
    uninstallCancel.focus();
  }

  function closeUninstallModal() {
    uninstallModal.classList.add("hidden");
    uninstallCheck.checked = false;
  }

  btnSettings.onclick = (e) => {
    e.stopPropagation();
    setSettingsMenuOpen(settingsMenu.classList.contains("hidden"));
  };
  settingsMenu.onclick = (e) => e.stopPropagation();
  settingsUninstall.onclick = () => openUninstallModal();
  uninstallCancel.onclick = () => closeUninstallModal();
  uninstallCheck.onchange = () => renderUninstallModal(lastPanelData);
  uninstallRun.onclick = () => {
    const st = uninstallState(lastPanelData);
    if (!uninstallCheck.checked || st.armed || st.blocked || !st.known) return;
    closeUninstallModal();
    sendCommand({ op: "mapSafeUninstall", reqId: window.poeNextReqId() });
  };
  // 확인 창 바깥(어두운 막)을 누르면 닫는다. 카드 안은 그대로.
  uninstallModal.onclick = (e) => {
    if (e.target === uninstallModal) closeUninstallModal();
  };
  document.addEventListener("click", () => {
    if (!settingsMenu.classList.contains("hidden")) setSettingsMenuOpen(false);
  });

  // ---- C++ -> JS Interop 핸들러 ----
  window.poeUpdatePanel = (jsonStr) => {
    try {
      const data = JSON.parse(jsonStr);
      lastPanelData = data;
      closeSelectList();
      updateUiScaleSettings(data);
      panelBuildWarning?.classList.toggle("hidden", data.uiBuildMismatch !== true);
      // C-31: 탭 전환 직후 앞서 보낸 명령의 응답이 방금 선택한 탭을 되돌리지 못하게 600ms 보호
      if (data.activeTab && (Date.now() - lastManualTabSwitchAt > 600 || data.activeTab === activeTab)) {
        applyActiveTab(data.activeTab);
      }
      revalidateSelectedTarget(data);
      renderHeaderMeta(data);
      if (data.contentFeatures) lastLockSource = { contentFeatures: data.contentFeatures, maps: data.maps };
      renderSettingsState(data);
      renderKeyLabels(data);
      window.poeLayoutModule?.updateState(data.hudLayout);
      // 잠금 여부와 장비 탭 화면 종류는 패널 자료(contentFeatures)로 정해지므로, 바뀌면 탭 표시를 다시 맞춘다.
      const lockSignature = `${isTabLocked("gear")},${isTabLocked("maps")},${gearUsesGen1View()}`;
      if (lockSignature !== lastLockSignature) {
        lastLockSignature = lockSignature;
        applyActiveTab(activeTab);
      }
      const gen1Now = (data.gemGeneration ?? 0) >= 1;
      if (gen1Now !== skillsGen1) {
        sk2GrantId = null;
        if (sk2Mode === "grant") sk2Mode = "detail";
        skillsGen1 = gen1Now;
        applyActiveTab(activeTab);
      }
      if (skillsGen1) {
        renderSkills2(data);
        if (sk2Mode !== "uncut") renderUncut(data);
      } else {
        restoreUncutHome();
        updateTargetIndicator();
        renderSlots(data);
        renderInventory(data);
        renderUncut(data);
        renderStats(data);
      }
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
        if (skillsGen1 && upd.bow && slot.nativeAttack?.input === "bowRelease" &&
            (upd.bow.hail === undefined || (upd.bow.hail === true) === isHailGem(slot.gem)) &&
            Object.entries(upd.bow).some(([key, value]) => slot.nativeAttack[key] !== value)) {
          Object.assign(slot.nativeAttack, upd.bow);
          const comparison = sk2Selected === slot.slotIndex && sk2SideEl.querySelector(".bow-state");
          if (comparison) {
            const status = nativeAttackStatus(slot);
            comparison.textContent = status.text;
            comparison.classList.toggle("warn", status.warn);
          }
          const node = sk2Rows.querySelector(`[data-bow-status="${slot.slotIndex}"]`);
          if (node) {
            const status = nativeAttackStatus(slot);
            node.textContent = status.text;
            node.className = status.warn ? "sk2-sub-warn" : "sk2-sub-tag";
          }
          const details = sk2SideEl.querySelector(`[data-bow-details="${slot.slotIndex}"]`);
          if (details) details.replaceWith(sk2DetailStats(slot, lastPanelData));
          const metrics = sk2Rows.querySelector(`[data-bow-metrics="${slot.slotIndex}"]`);
          if (metrics) metrics.replaceWith(sk2Metrics(slot, lastPanelData));
        }
        if (upd.meta && slot.meta) slot.meta = upd.meta;
        if (upd.buff && slot.buff) slot.buff = upd.buff;
        // 세대 0 칸 카드, 세대 1 행(짧은 상태)과 오른쪽 상세(자세한 상태)를 각각 제자리에서 채운다.
        const roots = skillsGen1 ? [sk2Rows, sk2SideEl] : [slotsList];
        for (const root of roots) {
          const node = root.querySelector(`[data-runtime-slot="${upd.slotIndex}"]`);
          if (node) fillSlotRuntime(node, slot);
          (slot.gem.socketedGems || []).forEach((child, idx) => {
            if (child.kind !== "nativeSpell") return;
            const childNode = root.querySelector(`[data-runtime-child="${upd.slotIndex}:${idx}"]`);
            if (childNode) fillMetaChildStatus(childNode, slot, child, idx);
          });
        }
        if (skillsGen1) {
          const rowRt = sk2Rows.querySelector(`[data-sk2-runtime="${upd.slotIndex}"]`);
          if (rowRt) fillSk2RowRuntime(rowRt, slot);
        }
      }
    } catch (err) {
      showToast(false, `스킬 상태 갱신 오류: ${err && err.message ? err.message : "알 수 없는 오류"}`);
    }
  };

  window.poeOnPanelOpen = (jsonStr) => {
    hideToast();
    panelBackdrop.classList.remove("hidden");
    // 결정 308: 패널이 열린 동안 뒤의 HUD는 숨긴다(패널 안에 같은 정보가 있다).
    let tab = activeTab;
    let layout = false;
    if (jsonStr) {
      try {
        const parsed = JSON.parse(jsonStr);
        if (parsed && parsed.tab) {
          tab = parsed.tab;
        }
        layout = Boolean(parsed && parsed.layout);
      } catch (_) {
      }
    }
    applyActiveTab(tab);
    if (layout) window.poeLayoutModule?.open({ closesPanel: true });
    if (lastPanelData) {
      if (skillsGen1) renderSkills2(lastPanelData);
      else renderSlots(lastPanelData);
    }
    if (!requestedBuildCheck && hostBridgeAvailable()) {
      requestedBuildCheck = true;
      sendCommand({ op: "refresh" });
    }
  };

  window.poeOnPanelClose = () => {
    closeSelectList();
    window.poeLayoutModule?.onPanelClose();
    setSettingsMenuOpen(false);
    closeUninstallModal();
    selectedTarget = null;
    selectedUncutId = null;
    pendingUncutAction = null;
    lastPanelData = null;
    sk2GrantId = null;
    starterSeen = false;
    starterPending = null;
    starterPick = null;
    starterError = "";
    starterFocus = false;
    starterAll = false;
    pendingBow = null;
    bowSelection = null;
    sk2Picker = null;
    sk2Mode = "detail";
    bowView = null;
    sk2Hover = null;
    sk2SlotError = null;
    lastCommandSlot = null;
    hideToast();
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
      if (window.poeGearModule?.onCraftPreviewReply?.(Boolean(t.ok), t.message || "", t)) return;
      showToast(Boolean(t.ok), t.message || "", true, t);
    } catch (_) {
    }
  };

  // 결정 311: Esc는 페이지가 받는다(DLL이 Magelight에 Escape capture를 건다). 글자 칸 → 열린 창 → 패널 순으로 닫는다.
  // 한글 조합 중의 Esc는 IME가 가져가 여기 오지 않는다. PageUp(Magelight 토글 키)은 언제나 패널을 닫는다.
  function closeTopLayerOnEscape() {
    if (!uninstallModal.classList.contains("hidden")) {
      closeUninstallModal();
      return true;
    }
    if (!settingsMenu.classList.contains("hidden")) {
      setSettingsMenuOpen(false);
      return true;
    }
    if (activeTab === "tree") {
      const modal = document.querySelector("#tab-panel-tree .tree-modal:not(.hidden)");
      const closeBtn = modal && modal.querySelector(".tree-modal-head button");
      if (closeBtn) {
        closeBtn.click();
        return true;
      }
    }
    if (activeTab === "skills" && skillsGen1 && sk2Mode !== "detail") {
      const closeBtn = sk2SideEl && sk2SideEl.querySelector(".sk2-close");
      if (closeBtn) {
        closeBtn.click();
        return true;
      }
    }
    return false;
  }

  // 결정 311: 패널이 열린 동안의 탭 단축키(설정 메뉴나 INI에서 바꿀 수 있음). DLL이 DirectInput 스캔 코드를 보내 주면
  // 같은 물리 키의 KeyboardEvent.code로 바꿔 맞춘다. 지금 탭의 키면 닫고, 다른 탭의 키면 그 탭으로 간다.
  const DIK_TO_CODE = {
    0x02: "Digit1", 0x03: "Digit2", 0x04: "Digit3", 0x05: "Digit4", 0x06: "Digit5",
    0x07: "Digit6", 0x08: "Digit7", 0x09: "Digit8", 0x0A: "Digit9", 0x0B: "Digit0",
    0x01: "Escape", 0x0C: "Minus", 0x0D: "Equal", 0x0E: "Backspace", 0x0F: "Tab", 0x1C: "Enter",
    0x1D: "ControlLeft", 0x2A: "ShiftLeft", 0x36: "ShiftRight", 0x38: "AltLeft", 0x39: "Space", 0x3A: "CapsLock",
    0x45: "NumLock", 0x46: "ScrollLock", 0x56: "IntlBackslash",
    0x10: "KeyQ", 0x11: "KeyW", 0x12: "KeyE", 0x13: "KeyR", 0x14: "KeyT", 0x15: "KeyY", 0x16: "KeyU",
    0x17: "KeyI", 0x18: "KeyO", 0x19: "KeyP", 0x1A: "BracketLeft", 0x1B: "BracketRight",
    0x1E: "KeyA", 0x1F: "KeyS", 0x20: "KeyD", 0x21: "KeyF", 0x22: "KeyG", 0x23: "KeyH", 0x24: "KeyJ",
    0x25: "KeyK", 0x26: "KeyL", 0x27: "Semicolon", 0x28: "Quote", 0x29: "Backquote", 0x2B: "Backslash",
    0x2C: "KeyZ", 0x2D: "KeyX", 0x2E: "KeyC", 0x2F: "KeyV", 0x30: "KeyB", 0x31: "KeyN", 0x32: "KeyM",
    0x33: "Comma", 0x34: "Period", 0x35: "Slash",
    0x3B: "F1", 0x3C: "F2", 0x3D: "F3", 0x3E: "F4", 0x3F: "F5", 0x40: "F6", 0x41: "F7", 0x42: "F8",
    0x43: "F9", 0x44: "F10", 0x57: "F11", 0x58: "F12",
    0x47: "Numpad7", 0x48: "Numpad8", 0x49: "Numpad9", 0x4B: "Numpad4", 0x4C: "Numpad5", 0x4D: "Numpad6",
    0x4F: "Numpad1", 0x50: "Numpad2", 0x51: "Numpad3", 0x52: "Numpad0",
    0x37: "NumpadMultiply", 0x4A: "NumpadSubtract", 0x4E: "NumpadAdd", 0x53: "NumpadDecimal",
    0x9C: "NumpadEnter", 0xB5: "NumpadDivide", 0x9D: "ControlRight", 0xB8: "AltRight",
    0x64: "F13", 0x65: "F14", 0x66: "F15", 0x8D: "NumpadEqual", 0xB7: "PrintScreen", 0xC5: "Pause",
    0xDD: "ContextMenu", 0xF1: "Lang2", 0xF2: "Lang1",
    0xC7: "Home", 0xC8: "ArrowUp", 0xC9: "PageUp", 0xCB: "ArrowLeft", 0xCD: "ArrowRight",
    0xCF: "End", 0xD0: "ArrowDown", 0xD1: "PageDown", 0xD2: "Insert", 0xD3: "Delete",
  };
  let warnedUnmappedKeys = "";
  const TAB_BUTTONS = { skills: tabBtnSkills, tree: tabBtnTree, gear: tabBtnGear, maps: tabBtnMaps };

  function tabForKeyCode(code) {
    const keys = lastPanelData && lastPanelData.panelKeys;
    if (!keys || !code) return null;
    // 0은 그 단축키를 지운 것이다.
    const unmapped = Object.keys(TAB_BUTTONS).filter((tab) => Number(keys[tab]) > 0 && !DIK_TO_CODE[Number(keys[tab])]);
    const signature = unmapped.map((tab) => `${tab}=0x${Number(keys[tab]).toString(16)}`).join(",");
    if (signature && signature !== warnedUnmappedKeys) {
      // 대응표에 없는 키는 패널이 열린 동안 쓸 수 없다(닫힌 패널 열기는 DLL이 그대로 받음). Esc로는 닫힌다.
      warnedUnmappedKeys = signature;
      console.warn(`패널 단축키를 페이지 키로 바꾸지 못했습니다: ${signature}`);
    }
    for (const tab of Object.keys(TAB_BUTTONS)) {
      if (DIK_TO_CODE[Number(keys[tab])] === code) return tab;
    }
    return null;
  }

  document.addEventListener("keydown", (e) => {
    if (e.key === "Escape" || e.defaultPrevented || e.isComposing || e.repeat) return;
    if (panelBackdrop.classList.contains("hidden")) return;
    if (!uninstallModal.classList.contains("hidden") || !settingsMenu.classList.contains("hidden")) return;
    // 다른 조합키(Ctrl·Alt·Shift·Win)와 함께 누른 키는 단축키로 보지 않는다. 단축키 자체가 조합키이면 그 키의 눌림은
    // 받되, 다른 조합키가 함께 눌렸으면(예: 한영 전환용 Alt+Shift) 받지 않는다.
    const selfIs = (name) => e.code.startsWith(name);
    const otherModifier = (e.ctrlKey && !selfIs("Control")) || (e.altKey && !selfIs("Alt")) ||
      (e.shiftKey && !selfIs("Shift")) || e.metaKey;
    if (otherModifier) return;
    const target = e.target;
    if (target && (target.tagName === "INPUT" || target.tagName === "TEXTAREA" || target.tagName === "SELECT")) return;
    const tab = tabForKeyCode(e.code);
    if (!tab || !TAB_BUTTONS[tab]) return;
    e.preventDefault();
    if (activeTab === tab) {
      sendCommand({ op: "close" });
    } else {
      TAB_BUTTONS[tab].click();
    }
  });

  document.addEventListener("keydown", (e) => {
    if (e.key !== "Escape" || e.defaultPrevented || e.isComposing) return;
    if (panelBackdrop.classList.contains("hidden")) return;
    e.preventDefault();
    const target = e.target;
    const textLike = target && ((target.tagName === "INPUT" && !["checkbox", "radio", "button"].includes(target.type)) ||
      target.tagName === "TEXTAREA" || target.tagName === "SELECT");
    if (textLike) {
      target.blur();
      return;
    }
    if (closeTopLayerOnEscape()) return;
    sendCommand({ op: "close" });
  });

  applyUiScale();
})();
