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
  const sk2GrantsOpen = document.getElementById("sk2-grants-open");
  const sk2GrantCount = document.getElementById("sk2-grant-count");
  const sk2GrantList = document.getElementById("sk2-grant-list");
  const sk2Board = document.getElementById("sk2-board");
  const sk2SideEl = document.getElementById("sk2-side");
  const sk2Strip = document.getElementById("sk2-strip");
  const sk2SpiritBar = document.getElementById("sk2-spirit-bar");
  const sk2SpiritText = document.getElementById("sk2-spirit-text");
  const panelShell = document.querySelector(".panel-shell");

  const UI_PROTOCOL_VERSION = 8;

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
  window.addEventListener("resize", () => fitSk2List());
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
  // 세대 1 스킬 탭(결정 557). 칸 하나(빈 칸도 됨)가 늘 골라져 있다.
  // 가운데(sk2View): sockets · detail(자세히) · compare(활 보조 비교) · record(최근 발사)
  // 오른쪽(sk2Mode): pick(넣을 것 목록) · bag(가방 전체) · uncut(미가공 젬) · stats(전체 능력치) · grants(전직 스킬 목록) · grant(전직 스킬) · starter(시작 젬)
  let skillsGen1 = false;
  let sk2Selected = null;
  let sk2View = "sockets";
  let sk2Mode = "pick";
  let sk2List = { slot: null, kind: null, source: null, page: 0 };
  let sk2GrantId = null;
  let sk2Hover = null; // 스위치에 올렸을 때 켜면 되는 정신력 { cost, requested, reserved, blocked }
  let sk2Peek = ""; // 목록의 젬에 올렸을 때 가운데 한 줄에 보일 전체 설명
  let sk2SlotError = null; // { slot, message }
  let sk2Notice = null; // 방금 끝난 칸 명령 { slot, text, before: { gemId, figures } | null }
  let sk2NoticeTimer = 0;
  let sk2Sent = {}; // 아직 답을 받지 못한 칸 명령 { command, at }
  // 마지막으로 보낸 칸 명령 { slot, op, reqId, done, before }. 응답의 op·reqId가 같을 때만 그 칸에 결과를 붙인다.
  let lastCommandSlot = null;
  let bowSelection = null;
  let pendingBow = null;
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
      clearSk2Notice();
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
    if (isSkills && skillsGen1) fitSk2List(); // 다른 탭을 보는 동안에는 목록 높이를 잴 수 없었다.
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
      case "spell": return { text: "주문", cls: "badge-spell" };
      case "power": return { text: "파워", cls: "badge-spell" };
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

  function percentRates(stats) {
    const rate = value => Number((value || 0).toFixed(2));
    const fees = [];
    if (stats.manaPctPerSecond > 0) fees.push(["최대 마나", rate(stats.manaPctPerSecond)]);
    if (stats.lifePctPerSecond > 0) fees.push(["최대 생명력", rate(stats.lifePctPerSecond)]);
    return fees;
  }

  function nativeCostNotice(stats) {
    return stats.continuousCost ? "집중 주문은 원래 초당 매지카 비용을 냅니다." : "원본 주문의 기본 매지카 비용까지만 줄어듭니다.";
  }

  function formatSkillCost(stats, bloodMagic) {
    const rates = percentRates(stats);
    if (rates.length) return "초당 " + rates.map(([label, value]) => `${label} ${value}%`).join(" + ");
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
  // 뷰는 게임에서 0.25초마다 맞춰진다. 패널이 열려 있으면 게임이 멈춰 있어, 방금 넣은 젬과 주문의 값은 닫은 뒤에 생긴다.
  const PENDING_TEXT = "값은 패널을 닫은 뒤에 나옵니다.";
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
      node.textContent = PENDING_TEXT;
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
      runtimeLine(node, PENDING_TEXT, "runtime-pending");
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
      runtimeLine(node, "담긴 스카이림 원본 주문이 없어 발동하지 않습니다. 오른쪽의 '담을 주문'에서 고르세요.", "runtime-empty");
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

  function gloryBalance(s) {
    return `${s.glory ?? 0}/${s.gloryCapacity ?? s.gloryCost ?? 0}`;
  }

  function bannerPosition(b) {
    if (b.inside) return "범위 안";
    return b.lingerSeconds > 0 ? `범위 밖 · 효과 ${b.lingerSeconds}초 남음` : "범위 밖";
  }

  function fillBuffRuntime(node, b) {
    if (b.pending) {
      runtimeLine(node, PENDING_TEXT, "runtime-pending");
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
      case "windDancer":
      case "ghostDance": {
        const wind = b.kind === "windDancer";
        const unit = wind ? "단계" : "유령 연막";
        const activity = wind ? `반격 ${b.bursts ?? 0}회` : `연막 소모 ${b.recoveries ?? 0}회`;
        if (!b.active) {
          runtimeLine(node, wind ? "켜면 단계가 쌓입니다." : "켜면 유령 연막이 쌓입니다.", "runtime-empty");
          break;
        }
        runtimeLine(node, `${unit} ${b.stages} / ${b.maxStages} · ${activity}`);
        runtimeTrack(node, b.stages, b.maxStages, "runtime-fill-frost");
        if (b.stages < b.maxStages) runtimeLine(node, `다음 충전까지 ${b.nextRecoverySec ?? 0}초`);
        break;
      }
      case "sandblast":
        runtimeLine(node, b.seconds > 0 ? `모래 원반 ${b.seconds}초 남음` : "검을 들고 영광을 모은 뒤 포효 키로 사용합니다.");
        break;
      case "infernalCry":
      case "whispers":
        runtimeLine(node, `강화 공격 ${b.remaining ?? 0}회 남음`);
        if (b.count) runtimeLine(node, `${b.kind === "infernalCry" ? "폭발 표식" : "연결된 적"} ${b.count}명` + (b.seconds > 0 ? ` · 최대 ${b.seconds}초` : ""));
        break;
      case "banner": {
        const cost = Number(b.gloryCost) || 0;
        if (cost > 0) {
          runtimeLine(node, `영광 ${gloryBalance(b)} · 설치에 ${cost}`);
          runtimeTrack(node, Number(b.glory) || 0, Number(b.gloryCapacity ?? cost), "runtime-fill-ward");
        }
        if (b.seconds > 0) {
          runtimeLine(node, `깃발 ${b.seconds}초 남음 · ${bannerPosition(b)}`);
        }
        if (!b.active) {
          runtimeLine(node, "꺼져 있습니다. 깃발을 켠 뒤 영광을 모으세요.", "runtime-empty");
        } else if (cost > 0 && b.glory >= cost) {
          runtimeLine(node, b.seconds > 0 ? "포효 키(파워)로 깃발을 다시 세울 수 있습니다." : "포효 키(파워)로 깃발을 세울 수 있습니다.");
        } else if (cost > 0) {
          runtimeLine(node, `깃발을 세우려면 영광이 ${cost - (b.glory ?? 0)} 더 필요합니다.`, "runtime-empty");
        }
        break;
      }
      case "mark":
        if (b.coldSeconds > 0) runtimeLine(node, `냉기 추가 피해 +${b.coldGainPct}% · ${b.coldSeconds}초 남음`);
        if (b.count > 0) runtimeLine(node, `징표가 걸린 적 ${b.count}명 · ${b.seconds}초 남음`);
        else if (!b.coldSeconds) runtimeLine(node, "징표가 걸린 적이 없습니다. 적을 겨누고 포효 키(파워)로 겁니다.", "runtime-empty");
        break;
      case "offering":
        if (b.seconds > 0) runtimeLine(node, `공물 버프 ${b.seconds}초 남음`);
        else runtimeLine(node, "공물이 없습니다. 내가 소환하거나 되살린 대상을 겨누고 포효 키(파워)로 씁니다.", "runtime-empty");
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
        if (nc.manaCostFloor) card.appendChild(el("div", "slot-stats-line slot-native-note", nativeCostNotice(nc)));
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
          `칸 ${metaTarget + 1} 메타 젬에 담을 주문을 고르세요. 집중 주문, 땅을 겨누거나 대상을 지정하는 주문, 접촉 주문, 망토 주문은 담을 수 없습니다.`));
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

  // ---- 결정 557: 세대 1 스킬 탭 ----
  // 왼쪽은 스킬 칸 9개, 가운데는 고른 칸의 소켓과 수치, 오른쪽은 그 칸에 넣을 수 있는 것이다.
  // 늘 칸 하나(sk2Selected, 빈 칸도 됨)가 골라져 있고 세 열을 모두 그 칸에서 그린다. 배치 순서를 따로 기억하는 상태는 없다.
  const SVG_NS = "http://www.w3.org/2000/svg";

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

  function gemArt(gem, extraCls) {
    return window.poeGemArt.draw(gem, gemTone(gem.kind), extraCls);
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
    if (["gem.InfernalCry", "gem.WhispersOfTheDamned", "gem.Intimidate", "gem.AncestralCry"].includes(gem.gemId)) return "함성 · 파워";
    if (gem.gemId === "gem.Sandblast") return "검 공격 · 파워";
    if (gem.gemId === "gem.FreezingMark" || gem.gemId === "gem.SnipersMark") return "징표 · 파워";
    if (gem.kind === "power") return "파워";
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
      if (a.sneakSnipe && !a.resolved) return { text: "은신하고 활을 쏘면 이 칸의 저격 사용", warn: false };
      if (!a.resolved && a.resolvedSlot >= 0) return { text: `${label}는 칸 ${a.resolvedSlot + 1}에서 적용 중`, warn: false };
      if (a.notReady) return { text: `미준비 · ${fallback}`, warn: true };
      if (a.requirementUnmet) return { text: `요구치 미달 · ${fallback}`, warn: true };
      if (slot.gem.kind === "attack_bow" && !a.resourceKnown) return { text: "발사 비용 확인 중", warn: false };
      if (a.insufficientMagicka) return { text: `매지카 부족 · ${fallback}`, warn: true };
      if (a.insufficientHealth) return { text: `생명 부족 · ${fallback}`, warn: true };
      const ammo = slot.skillState;
      if (a.resolved && ammo?.known && (slot.gem.gemId === "gem.OilGrenade" || slot.gem.gemId === "gem.IncendiaryShot")) {
        if (ammo.pending) return { text: "발사 확인 중 · 평범한 볼트", warn: true };
        if (!ammo.loaded) return { text: (slot.gem.gemId === "gem.OilGrenade" ? "유탄 충전 중" : "다시 장전 중") + " · 평범한 볼트", warn: true };
      }
      if (isHailGem(slot.gem) && a.resolved && a.loadedBolts === 0) return { text: "탄약 비축 중 · 평범한 볼트", warn: true };
    }
    if (a.resolved && a.sword && a.weaponMismatch) return { text: "한손검 또는 양손검 필요", warn: true };
    if (a.resolved && a.snipe) return { text: a.sneakSnipe ? "은신 중 저격 적용 · 완전히 당긴 직후 발사" : "저격 적용 · 완전히 당긴 직후 발사", warn: false };
    if (a.resolved && a.weaponMismatch) return { text: `지금 든 무기로는 꺼짐 · 원래 ${label}`, warn: true };
    if (a.resolved && a.cycloneFirst) return { text: "강공격을 누르면 회오리바람이 대신 나감", warn: true };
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

  function slotSpiritCost(slot) {
    return (slot && slot.computed && slot.computed.spiritCost) ? Number(slot.computed.spiritCost) : 0;
  }

  function slotReservable(slot) {
    if (!slot || !slot.gem) return false;
    return slot.reservable === undefined
      ? (slot.gem.kind === "aura" || slot.gem.kind === "herald")
      : Boolean(slot.reservable);
  }

  function heldSkillLabel(slot) {
    if (slot?.gem?.gemId === "gem.Pounce") return "징표";
    if (slot?.gem?.gemId === "gem.Blasphemy") return "저주";
    if (slot?.gem?.gemId === "gem.ProjectedMirage") return "공격";
    return "";
  }

  function heldSkillCandidate(item, index) {
    return item.kind !== "support" && item.slotChecks?.some(check => check.slot === index && check.heldSkill);
  }

  function missingHeldSkill(slot) {
    if (!slotReservable(slot) || !heldSkillLabel(slot)) return false;
    if (slot.ifOn?.missingLinkedSkill) return true;
    const linked = slot.gem.socketedGems?.filter(child => child.kind !== "support") || [];
    return linked.length !== 1 || !!linked[0].reason || (slot.auraRequested && !slot.auraActive && slot.computed?.spiritCost === 0);
  }

  function isMetaSlot(slot) {
    return Boolean(slot && slot.gem && slot.gem.kind === "trigger");
  }

  // done은 성공했을 때 가운데에 보일 글이다. 없으면 게임이 보낸 글을 쓴다.
  // 답을 받아 화면을 새로 그리기 전에 같은 단추를 또 누른 것은 한 번으로 친다.
  function sendSlotCommand(payload, done) {
    if (pendingBow && payload.slot === pendingBow.slot && payload.op !== "setBowSupports") return;
    const same = JSON.stringify(payload);
    if (same === sk2Sent.command && Date.now() - sk2Sent.at < 1000) return;
    sk2Sent = { command: same, at: Date.now() };
    const reqId = Number.isInteger(payload.reqId) ? payload.reqId : window.poeNextReqId();
    const slot = lastPanelData?.slots?.[payload.slot];
    lastCommandSlot = Number.isInteger(payload.slot) ? { slot: payload.slot, op: payload.op, reqId, done,
      before: slot?.occupied && slot.gem ? { gemId: slot.gem.gemId, figures: sk2Figures(slot, lastPanelData) } : null } : null;
    sk2SlotError = null;
    clearSk2Notice();
    sendCommand({ ...payload, reqId });
  }

  // 서버 응답이 마지막 칸 명령의 것인지. 응답에 op·reqId가 실려 있으면(게임) 둘 다 같아야 하고,
  // 실려 있지 않으면(예전 형식) 예전처럼 마지막 칸 명령의 응답으로 본다.
  function isSlotCommandReply(detail) {
    const d = detail || {};
    if (d.op === undefined && d.reqId === undefined) return true;
    return Boolean(lastCommandSlot && d.op === lastCommandSlot.op && Number(d.reqId) === lastCommandSlot.reqId);
  }

  // 칸 명령이 끝난 뒤 가운데 한 줄에 잠깐 보이는 결과. 달라진 수치는 그릴 때 견주므로 새 자료가 응답보다 늦게 와도 맞다.
  function clearSk2Notice() {
    clearTimeout(sk2NoticeTimer);
    sk2Notice = null;
  }

  function showSk2Notice(sent, message) {
    clearSk2Notice();
    sk2Notice = { slot: sent.slot, text: sent.done || message, before: sent.before };
    sk2NoticeTimer = setTimeout(() => {
      clearSk2Notice();
      const slot = lastPanelData?.slots?.[sk2Selected];
      const node = sk2Board.querySelector("[data-sk2-status]");
      if (slot && node) fillSk2Status(node, slot, lastPanelData);
    }, 6000);
  }

  // 목적격 조사. 젬 이름 끝의 I·II는 '원'·'투'로 읽는다.
  function withObject(name) {
    const last = name.charCodeAt(name.length - 1);
    if (last >= 0xac00 && last <= 0xd7a3) return name + ((last - 0xac00) % 28 ? "을" : "를");
    if (/ II$/.test(name)) return name + "를";
    if (/ I$/.test(name)) return name + "을";
    return name + "을(를)";
  }

  // A queued cooldown may belong to the same skill before its support was removed.
  function hasStrikeTimer(slot) {
    return slot.skillState?.strikeInterval > 0 && slot.gem.socketedGems?.some(
      (child, i) => child.gemId === "sup.AncestralCall2" && !childProblem(slot, child, i));
  }

  // ---- 칸 수치 ----
  // 칸 하나의 수치를 이름과 값의 목록으로 만든다. 가운데 아래 네 칸(main), 왼쪽 행의 짧은 글(row는 그때 쓸 이름), 자세한 표,
  // 보조를 끼웠을 때의 변화가 모두 이 목록에서 나온다. extra는 표에만 보이는 내역과 상태다.
  function sk2Figures(slot, data) {
    const list = [];
    const add = (label, value, opts) => list.push({ label, value: String(value), ...opts });
    const MAIN = { main: true };
    const EXTRA = { extra: true };
    const gem = slot.gem;
    const more = (value) => Number.isFinite(value) && value !== 1;
    const chain = (stats, title = "연쇄") => {
      if (!(stats.chainCount > 0)) return;
      add(title, `+${stats.chainCount}`);
      if (more(stats.afterChainDamageMult)) add("연쇄 후 명중 피해", `×${Number(stats.afterChainDamageMult.toFixed(2))}`);
    };

    if (gem.kind === "nativeSpell") {
      const nc = slot.nativeComputed;
      if (!nc) return list;
      add("원본 피해", `×${nc.damageMult}`, { main: true, row: "피해" });
      add("치명타", nc.cannotCrit ? "불가" : `${nc.critPct}%`, MAIN);
      add("마나 비용", `×${nc.manaCostMult}`, { main: true, row: "마나" });
      if (nc.additionalProjectiles > 0) add("추가 투사체", `+${nc.additionalProjectiles}`, MAIN);
      if (Number.isFinite(nc.castSpeedMult)) add("시전 속도", `×${nc.castSpeedMult}`, MAIN);
      if (more(nc.passiveDamageMult)) add("그중 노드·장비", `×${nc.passiveDamageMult}`, EXTRA);
      if (more(nc.areaDamageMult)) add("범위 피해", `×${nc.areaDamageMult}`);
      if (nc.penetrationPct > 0) add("저항 관통", `${nc.penetrationPct}%`);
      if (nc.pierceCount > 0) add("관통", `${nc.pierceCount}회`);
      else if (nc.pierceChancePct > 0) add("관통 확률", `${nc.pierceChancePct}%`);
      if ((nc.pierceCount > 0 || nc.pierceChancePct > 0) && more(nc.piercedEnemyDamageMult)) add("관통 후 피해", `×${nc.piercedEnemyDamageMult}`);
      if (nc.forkEnabled) add("갈래", more(nc.forkedDamageMult) ? `적중 후 두 발 · 피해 ×${nc.forkedDamageMult}` : "적중 후 두 발");
      chain(nc);
      if (nc.echoCascades > 0) add("메아리", `+${nc.echoCascades}번`);
      if (nc.maxSeals > 0) add("촉발 봉인", more(nc.repeatDamageMult) ? `${nc.maxSeals}개 · 반복 피해 ×${nc.repeatDamageMult}` : `${nc.maxSeals}개`);
      if (nc.areaSizeIgnored) add("범위 크기 보조", "원본 주문에는 적용 안 됨", EXTRA);
      if (nc.manaCostFloor) add("비용 제한", nc.continuousCost ? "원래 초당 비용 유지" : "기본 비용까지 감소", EXTRA);
      return list;
    }

    if (gem.gemId === "gem.ManaRemnants" && data.stats?.bloodMagic)
      add("피의 마법", "습득만 가능 · 마나 회복 없음", MAIN);
    const live = slot.skillState;
    if (live) {
      const current = row => ({ main: true, row });
      if (gem.gemId === "gem.ProjectedMirage" && slot.auraActive && live.known) {
        add("신기루", live.active > 0 ? live.active + "초 남음" : live.remaining > 0 ? "재사용 대기" : "질주 대기", current("신기루"));
        if (live.remaining > 0) add("다음 발동까지", live.remaining + "초", MAIN);
      } else if (gem.gemId === "gem.IncendiaryShot" || gem.gemId === "gem.OilGrenade") {
        const grenade = gem.gemId === "gem.OilGrenade";
        add(grenade ? "남은 유탄" : "장전한 볼트", live.known ? live.loaded + " / " + live.capacity : "석궁 확인 중", current("탄약"));
        if (live.known && live.remaining > 0) add(grenade ? "다음 충전까지" : "장전 완료까지", live.remaining + "초", MAIN);
      } else if (gem.gemId === "gem.ManaRemnants" && slot.auraActive) {
        add("잔류물", live.drops + "개", current("잔류물"));
        if (!data.stats?.bloodMagic) add("초과 매지카", live.overflow, MAIN);
      } else if (gem.gemId === "gem.ScavengedPlating" && slot.auraActive) {
        add("방어구 조각", live.plating + " / " + live.maximum, current("조각"));
        add("방어도", "×" + live.defence, MAIN);
        add("추가 물리 가시 평균", live.thorns, MAIN);
      } else if (gem.gemId === "gem.Convalescence" && slot.auraActive) {
        add("보호막", live.recovering ? "재충전 중" : live.cooldown > 0 ? live.cooldown + "초 대기" : "재사용 가능", current("요양"));
      } else if (live.shades !== undefined) {
        if (gem.gemId === "gem.BladeVortex") {
          add("회전 칼날", live.blades + "개", current("칼날"));
          if (live.channel) add("상태", "집중 유지 중", MAIN);
        }
        if (gem.gemId === "gem.Eclipse") add("일식", !live.eclipse ? "꺼짐" :
          live.drainIn > 0 ? live.drainIn + "초 후 소모" : "소모 중", current("일식"));
        if (gem.gemId === "gem.GrimBargain" && slot.auraActive)
          add("재생", live.regen > 0 ? live.regen + "초 남음" : "치명타 대기", current("재생"));
        if (gem.gemId === "gem.Shroud" || live.hidden) {
          add("은신", live.hidden ? "유지 중" : "해제", current("은신"));
          if (live.hidden) add("발각 진행도", live.detection + "%", MAIN);
        }
        if (live.shades || gem.gemId === "gem.Shroud") {
          add("음영", live.shades + "개", current("음영"));
          if (live.shadeTime > 0) add("마지막 음영 소멸", live.shadePaused ?
            "일식 종료 " + live.shadeTime + "초 후" : live.shadeTime + "초 후");
        }
        if (live.darkness || gem.gemId === "gem.Eclipse") add("어둠", live.darkness, MAIN);
      }
      if (hasStrikeTimer(slot)) {
        add("선대 메아리", live.strikeWait > 0 ? live.strikeWait + "초 대기" : "준비됨", current("선대"));
        add("타격", live.strikeInterval + "초마다 2회 · 각 50%");
      }
    }

    if (slot.nativeAttack && !slot.nativeAttack.sword) {
      const na = slot.nativeAttack;
      const bow = na.input === "bowRelease";
      add("적중 피해", `×${na.hitDamageMult}`, { main: true, row: "피해" });
      if (bow) {
        if (gem.kind === "attack_bow" && (na.magickaCost > 0 || !na.healthCost))
          add(na.snipe ? "초당 매지카" : "발사당 매지카", na.resourceKnown ? `${na.magickaCost}${na.insufficientMagicka ? " · 부족" : ""}` : "확인 중", { main: true, row: na.snipe ? "초당 매지카" : "매지카" });
        if (na.healthCost > 0) add(na.snipe ? "초당 생명력" : "발사당 생명력", `${na.healthCost}${na.insufficientHealth ? " · 부족" : ""}`, { main: true, row: na.snipe ? "초당 생명력" : "생명력" });
        if (na.snipe && na.perfectSec > 0) {
          add("정시 발사", `완전히 당긴 후 ${na.perfectSec}초 이내`, MAIN);
          add("최소 당김", `${na.minDrawSec}초`);
          if (na.sneakSnipe) add("전환", "은신할 때 저격 사용");
        }
        if (isHailGem(gem)) {
          const ammo = hailAmmoStatus(na);
          if (ammo !== null) {
            add("탄약", ammo, { main: true, row: "탄약" });
            if (Number.isInteger(na.reloadMs) && na.reloadMs > 0) add("볼트 생성", `${na.reloadMs / 1000}초마다 1발`);
          }
          add("일제사격", "장전한 볼트 전부 발사");
          if (!na.weaponMismatch && na.extraRain === 1) add("추가 비 투사체", "+1발");
        } else {
          // 추가 투사체도 함께 흩어지는 파편이라 파편 수에 이미 들어 있다.
          if (na.fragments > 0) add("파편", `${na.fragments}개`, MAIN);
          else if (na.additionalProjectiles > 0) add("추가 화살", `+${na.additionalProjectiles}발`, MAIN);
          if (na.pierceCount > 0) add("관통", `${na.pierceCount}회`, MAIN);
          if (na.forkEnabled) add("갈래", "적중 후 두 발");
          chain(na, na.beamChain ? "번개 줄기 연쇄" : "화살 연쇄");
        }
        if (more(na.critChanceMult)) add("치명타 확률", `×${na.critChanceMult}`);
        if (more(na.critBonusMult)) add("치명타 추가 피해", `×${na.critBonusMult}`);
      } else {
        if (na.input === "powerAttack") add("기력 비용", `×${na.costMult}`, MAIN);
        // 횟수는 이 입력을 지금 맡은 칸에만 보인다(같은 공격을 연결해 둔 다른 칸이 터뜨린 것으로 읽히지 않게).
        const count = (label, value) => { if (na.resolved && value > 0) add(label, `${value}번`, EXTRA); };
        if (na.aftershockChancePct > 0) {
          add("여진 확률", `${na.aftershockChancePct}%`, MAIN);
          count("불러온 뒤 여진", na.aftershockCount);
        }
        if (na.ancestralStrikeIntervalSec > 0 && !hasStrikeTimer(slot))
          add("선대 메아리", na.ancestralStrikeIntervalSec + "초마다 2회 · 각 50%", MAIN);
        if (na.ancestralIntervalSec > 0) {
          add("조상 강화", `${na.ancestralIntervalSec}초마다 피해 ×${na.ancestralDamageMult}`, MAIN);
          count("불러온 뒤 조상 강화", na.ancestralCount);
        }
      }
      if (more(na.weaponDamageMult)) add("그중 무기", `×${na.weaponDamageMult}`, EXTRA);
      if (more(na.passiveDamageMult)) add("그중 노드·장비", `×${na.passiveDamageMult}`, EXTRA);
      if (bow && !na.resolved && (na.requirementUnmet || na.notReady)) add("사용 조건", na.notReady ? "미준비" : "요구치 미달", EXTRA);
      if (bow) add("필요 무기", `${firesBolts(gem) ? "석궁" : "활"} · 장착 ${na.weaponMismatch ? "필요" : "중"}`, EXTRA);
      return list;
    }

    const c = slot.computed;
    if (!c) return list;
    if (slotReservable(slot) || isMetaSlot(slot)) {
      sk2RuntimeFigures(slot, add);
      if (slot.triggerCount !== undefined) add("발동", `${slot.triggerCount}번`, MAIN);
      if (missingHeldSkill(slot)) add("정신력", "젬 연결 후 계산", MAIN);
      else add("정신력", c.spiritCost ?? 0, MAIN);
      if (slot.powerSlot && (c.manaCost || c.lifeCost)) {
        if (c.manaCost > 0) add("명령 마나", c.manaCost, MAIN);
        if (c.lifeCost > 0) add("명령 생명력", c.lifeCost, MAIN);
        if (c.cooldownSec > 0) add("재사용 대기", c.cooldownSec + "초");
      }
      if (c.gloryCost > 0 && !slot.buff) {
        add("영광", gloryBalance(c));
        add("필요 영광", c.gloryCost);
      }
      return list;
    }
    const power = gem.kind === "power";
    if (!power && !["gem.ElementalWeakness", "gem.Despair", "gem.ManaTempest", "gem.Blasphemy"].includes(gem.gemId)) {
      add("피해", c.avgDamage, { main: true, row: "피해" });
      if (c.areaDamage !== undefined) add("폭발 피해", c.areaDamage, MAIN);
      add("치명타", `${c.critPct}%`, MAIN);
    }
    const every = c.costPerSecond ? "초당 " : "";
    const rates = percentRates(c);
    for (const [label, amount] of rates) add("초당 " + label, amount + "%", { main: true, row: label });
    const mana = c.manaCost > 0 || !(rates.length || c.lifeCost > 0 || data.stats?.bloodMagic);
    const life = c.lifeCost > 0 || (!rates.length && data.stats?.bloodMagic);
    if (mana && Number.isFinite(c.manaCost)) add(`${every}마나`, c.manaCost, { main: true, row: `${every}마나` });
    if (life && Number.isFinite(c.lifeCost)) add(`${every}생명력`, c.lifeCost, { main: true, row: `${every}생명력` });
    if (!power) {
      if ((c.projectileCount ?? 1) > 1) add("투사체", `${c.projectileCount}발`, MAIN);
      if (c.areaMult !== undefined) add("반경", `×${c.areaMult}`, MAIN);
      if (c.gloryCost > 0) {
        add("영광", gloryBalance(c));
        add("필요 영광", c.gloryCost);
      }
      if (c.pierceCount > 0) add("관통", `${c.pierceCount}회`);
      if (c.forkEnabled) add("갈래", "적중 후 두 발");
      chain(c);
      if (c.spellRepeatCount > 0) add("반복", `+${c.spellRepeatCount}번`);
    }
    if (power && c.gloryCost > 0) {
      add("영광", gloryBalance(c), { main: true, row: "영광" });
      add("필요 영광", c.gloryCost);
    }
    if (c.cooldownSec > 0) add("재사용 대기", `${c.cooldownSec}초`, power ? MAIN : undefined);
    sk2RuntimeFigures(slot, add);
    return list;
  }

  // 메타 에너지와 버프 단계처럼 전투 중에 바뀌는 값. 꺼 둔 버프의 값은 보이지 않는다.
  function sk2RuntimeFigures(slot, add) {
    const LIVE = (row) => ({ main: true, row });
    if (slot.meta) {
      const m = slot.meta;
      add("에너지", m.pending ? "–" : !m.valuesLoaded ? "읽지 못함" : `${Number(m.energy) || 0} / ${Number(m.maxEnergy) || 0}`, LIVE("에너지"));
      add("발동", `${m.triggers ?? 0}번`, { main: true });
      return;
    }
    const b = slot.buff;
    if (!b) return;
    if (b.pending) {
      add("상태", "–", LIVE("상태"));
      return;
    }
    const spent = b.active || b.kind === "mark" || b.kind === "offering" || (b.kind === "banner" && b.seconds > 0);
    if (!spent) return;
    switch (b.kind) {
      case "ironWard":
        add("저장한 피해", `${b.stored ?? 0} / ${b.maxStored ?? 0}`, LIVE("저장"));
        add("방출", `${b.releases ?? 0}번`, { main: true });
        break;
      case "arcticArmour":
        add("단계", `${b.stages ?? 0} / ${b.maxStages ?? 0}`, LIVE("단계"));
        add("폭발", `${b.bursts ?? 0}번`, { main: true });
        break;
      case "windDancer":
      case "ghostDance": {
        const wind = b.kind === "windDancer";
        const label = wind ? "단계" : "유령 연막";
        add(label, `${b.stages ?? 0} / ${b.maxStages ?? 0}`, LIVE(label));
        if (b.stages < b.maxStages) add("다음 충전", `${b.nextRecoverySec ?? 0}초`, { main: true });
        add(wind ? "반격" : "연막 소모", `${(wind ? b.bursts : b.recoveries) ?? 0}번`);
        break;
      }
      case "infernalCry":
      case "whispers":
        add("강화 공격", `${b.remaining ?? 0}회`, LIVE("강화"));
        add(b.kind === "infernalCry" ? "폭발 표식" : "연결된 적", `${b.count ?? 0}명` + (b.seconds > 0 ? ` · 최대 ${b.seconds}초` : ""), { main: true });
        break;
      case "sandblast":
        if (b.seconds > 0) add("모래 원반", `${b.seconds}초`, LIVE("원반"));
        break;
      case "banner":
        if (b.gloryCost > 0) {
          add("영광", gloryBalance(b), LIVE("영광"));
          add("설치 비용", b.gloryCost, LIVE("설치에"));
        }
        if (b.seconds > 0) {
          add("깃발", `${b.seconds}초`, LIVE("깃발"));
          add("적용 범위", bannerPosition(b), LIVE("상태"));
        }
        break;
      case "timeOfNeed":
        add("다음 회복", `${b.nextRecoverySec ?? 0}초`, LIVE("다음 회복"));
        add("회복", `${b.recoveries ?? 0}번`, { main: true });
        break;
      case "mark":
        if (b.coldSeconds > 0) add("추가 냉기 피해", `+${b.coldGainPct}% · ${b.coldSeconds}초`, LIVE("냉기"));
        add("징표", b.count > 0 ? `${b.count}명 · ${b.seconds}초` : "없음", LIVE("징표"));
        break;
      case "offering":
        add("공물", b.seconds > 0 ? `${b.seconds}초` : "없음", LIVE("공물"));
        break;
      default:
        add("상태", "수치를 읽지 못함", LIVE("상태"));
        break;
    }
  }

  // 두 목록에서 달라진 수치만 "마나 18 → 27"처럼 적는다. 새로 생긴 수치는 값만 적는다.
  function figureChanges(before, after) {
    const old = new Map(before.map(f => [f.label, f.value]));
    const changes = [];
    for (const f of after) {
      if (f.extra || old.get(f.label) === f.value) continue;
      changes.push(old.has(f.label) ? `${f.label} ${old.get(f.label)} → ${f.value}` : `${f.label} ${f.value}`);
    }
    return changes;
  }

  // next는 보조를 끼웠을 때 지금 칸 자료와 달라지는 값만 담고 있다(UiBridge SocketPreviewJson).
  function socketGains(slot, next, data) {
    if (!next) return [];
    const after = { ...slot };
    for (const key of ["computed", "nativeComputed", "nativeAttack"]) {
      if (slot[key]) after[key] = { ...slot[key], ...next };
    }
    return figureChanges(sk2Figures(slot, data), sk2Figures(after, data));
  }

  // ---- 왼쪽: 정신력 막대와 칸 행 ----
  // 켜진 칸의 예약을 쌓아 보이고, 꺼진 젬의 스위치에 올리면 켰을 때를 미리 보인다.
  function renderSk2Spirit(data) {
    sk2SpiritBar.textContent = "";
    const stats = data.stats || {};
    const max = Math.max(0, Number(stats.spiritMax ?? 100));
    const reserved = Number(stats.spiritReserved ?? 0);
    const left = Math.max(0, max - reserved);
    const names = [];
    const width = cost => `${Math.max(0, Math.min(100, cost / Math.max(1, max) * 100))}%`;
    const totems = Math.min(reserved, Number(stats.totemReservedSpirit ?? 0));
    sk2SpiritBar.classList.toggle("with-totem", totems > 0);
    if (totems > 0) {
      const seg = el("div", "sk2-spirit-seg tone-native");
      seg.style.width = width(totems);
      sk2SpiritBar.appendChild(seg);
      names.push(`토템 ${totems}`);
    }
    for (const slot of data.slots || []) {
      if (!slot.occupied || !slotReservable(slot) || !slot.auraActive) continue;
      const cost = slotSpiritCost(slot);
      const seg = el("div", `sk2-spirit-seg tone-${gemTone(slot.gem.kind)}`);
      seg.style.width = width(cost);
      sk2SpiritBar.appendChild(seg);
      names.push(`${slot.gem.name} ${cost}`);
    }
    // 요구치 미달이나 맞지 않는 무기로 꺼진 칸은 정신력 문제가 아니므로 빼고, 정신력이 모자라 적용되지 않은 칸만 알린다.
    const blocked = (data.slots || []).find(s => s.occupied && slotReservable(s) && s.auraRequested && !s.auraActive &&
      !s.auraWeaponUnmet && !missingHeldSkill(s) && !sk2RequirementUnmet(s, data));
    let text = `${reserved} 예약 · ${left} 남음`;
    let tone = reserved > max ? "is-over" : "";
    if (sk2Hover) {
      // 무기가 맞지 않아 잠시 꺼진 젬의 몫도 요청(requested)에 남아 있어, 남은 정신력이 넉넉해 보여도 켤 수 없을 수 있다.
      const { requested, reserved: after, blocked: why } = sk2Hover;
      const fits = !why && requested <= max;
      const seg = el("div", `sk2-spirit-seg sk2-spirit-preview${fits ? "" : " is-over"}`);
      seg.style.width = width(Math.min(left, fits ? after - reserved : sk2Hover.cost));
      sk2SpiritBar.appendChild(seg);
      text = why || (fits ? `켜면 ${after} 예약 · ${max - after} 남음` : `켜려면 ${requested - max} 부족`);
      tone = fits ? "is-preview" : "is-over";
    } else if (blocked) {
      text = `${blocked.gem.name} ${slotSpiritCost(blocked)} 필요 · ${left} 남음`;
      tone = "is-over";
    }
    sk2SpiritText.textContent = text;
    sk2SpiritText.className = `sk2-spirit-text ${tone}`;
    sk2SpiritText.title = names.length ? `예약: ${names.join(" · ")}` : "켜 둔 버프·메타 젬이 없습니다.";
    sk2SpiritBar.title = sk2SpiritText.title;
    sk2SpiritBar.setAttribute("aria-label", `정신력 ${text}. ${sk2SpiritText.title}`);
  }

  function sk2RequirementUnmet(slot, data) {
    return data.enforceGemRequirements !== false && slot.computed?.requirementMet === false;
  }

  // 켜고 끄는 스킬의 지금 상태. 왼쪽 스위치와 가운데 단추가 함께 쓴다.
  function sk2SwitchState(slot, data) {
    const cost = slotSpiritCost(slot);
    if (slot.auraActive) return { cost, state: "on", label: "켜짐", title: `정신력 ${cost}을 예약하고 있습니다. 누르면 끕니다.` };
    if (missingHeldSkill(slot)) {
      const what = heldSkillLabel(slot);
      const present = slot.gem.socketedGems?.some(child => child.kind !== "support");
      const missing = what + (present ? " 확인" : " 필요");
      // A reservation of zero here is a missing input, not a free skill.
      return { cost: null, state: "blocked", label: slot.auraRequested ? "켜기 취소" : missing,
        title: (slot.ifOn?.blocked || ("요구치를 충족한 " + what + " 젬을 하나 담으세요.")) +
          (slot.auraRequested ? " 조건이 맞으면 자동으로 켜집니다. 누르면 켜기를 취소합니다." : "") };
    }
    if (slot.gem?.gemId === "gem.ProjectedMirage" && (slot.auraWeaponUnmet || slot.ifOn?.weaponBlocked)) {
      const child = slot.gem.socketedGems.find(g => g.kind !== "support");
      const weapon = child?.firesBolts ? "석궁" : "활";
      return { cost, state: "blocked", label: weapon + " 필요",
        title: child.name + "에 맞는 " + weapon + "을 장착하세요." +
          (slot.auraRequested ? " 장착하면 자동으로 켜집니다. 누르면 켜기를 취소합니다." : "") };
    }
    if (!slot.auraRequested) return { cost, state: "off", label: "꺼짐", title: `켜면 정신력 ${cost}을 예약합니다.` };
    if (slot.auraWeaponUnmet) return { cost, state: "blocked", label: "무기 필요",
      title: "든 무기로는 쓸 수 없어 꺼져 있습니다. 무기를 들면 저절로 켜집니다. 누르면 켜기를 취소합니다." };
    return { cost, state: "blocked", label: sk2RequirementUnmet(slot, data) ? "요구치 미달" : "정신력 부족",
      title: "켜 두었지만 적용되지 않았습니다. 누르면 켜기를 취소합니다." };
  }

  function sk2Switch(slot, data, cls, focusKey, text) {
    const s = sk2SwitchState(slot, data);
    const btn = el("button", `${cls} is-${s.state}`);
    btn.append(...text(s));
    btn.type = "button";
    btn.title = s.title;
    btn.dataset.focus = focusKey;
    btn.setAttribute("role", "switch");
    btn.setAttribute("aria-checked", String(s.state === "on"));
    btn.setAttribute("aria-label", s.cost === null ? `${slot.gem.name} ${s.label}, ${s.title}`
      : `${slot.gem.name} ${s.label}, 정신력 ${s.cost}`);
    const hover = (on) => {
      if (on ? s.state !== "off" : !sk2Hover) return;
      sk2Hover = on && slot.ifOn ? { cost: s.cost, ...slot.ifOn } : null;
      renderSk2Spirit(data);
    };
    btn.onmouseenter = () => hover(true);
    btn.onmouseleave = () => hover(false);
    btn.onclick = (ev) => {
      ev.stopPropagation();
      sk2Hover = null;
      sendSlotCommand({ op: "toggleAura", slot: slot.slotIndex });
    };
    return btn;
  }

  // 행의 둘째 줄. 고쳐야 할 것이 있으면 그것을, 아니면 핵심 수치를 짧게 적는다. 자세한 설명은 가운데가 맡는다.
  function sk2RowNote(slot, data) {
    // 괄호 안의 자세한 수치는 가운데에 나온다. 행에는 이유만 적는다.
    if (sk2SlotError?.slot === slot.slotIndex) return { text: sk2SlotError.message.replace(/ \(.*$/, ""), cls: "sk2-row-error" };
    if (!slot.occupied) return { text: "스킬 넣기", cls: "" };
    const gem = slot.gem;
    const warn = "is-warn";
    if (gem.reason) return { text: gem.reason, cls: warn };
    if (slot.computed?.requirementMet === false) return { text: "요구치 미달", cls: warn };
    const attack = nativeAttackStatus(slot);
    if (attack?.warn) return { text: attack.text, cls: warn };
    if (attack && slot.nativeAttack.sneakSnipe && !slot.nativeAttack.resolved) return { text: "은신 발사 · 저격", cls: "" };
    if (attack && !slot.nativeAttack.resolved && slot.nativeAttack.resolvedSlot >= 0)
      return { text: `대기 · 칸 ${slot.nativeAttack.resolvedSlot + 1} 적용 중`, cls: "" };
    if (slot.meta && !slot.meta.pending && slot.meta.valuesLoaded && !(gem.socketedGems || []).some(ch => ch.kind === "nativeSpell"))
      return { text: "담긴 주문 없음", cls: warn };
    if (missingHeldSkill(slot)) {
      const child = gem.socketedGems?.find(ch => ch.kind !== "support");
      const hint = child?.reason || (slot.auraRequested ? "자동 켜기 대기" :
        heldSkillLabel(slot) === "저주" ? "절망 또는 원소 약화" : "활·석궁 공격 젬");
      return { text: hint, cls: warn };
    }
    if (slotReservable(slot) && !slot.auraActive) return { text: slot.powerSlot ? "포효 키로 사용" : skillKindLabel(gem), cls: "" };
    const live = slot.skillState;
    if (live?.shades !== undefined && hasStrikeTimer(slot)) {
      const strike = live.strikeWait > 0 ? live.strikeWait + "초" : "준비";
      const state = [live.hidden && "은신", live.shades > 0 && "음영 " + live.shades, "선대 " + strike];
      return { text: state.filter(Boolean).join(" · "), cls: "" };
    }
    const parts = sk2Figures(slot, data).filter(f => f.row).map(f => `${f.row} ${f.value}`);
    return { text: parts.join(" · ") || skillKindLabel(gem), cls: "" };
  }

  function fillSk2RowNote(node, slot, data) {
    const note = sk2RowNote(slot, data);
    // 조합에 둔 스킬은 어느 버튼인지 목록에서도 보인다. 고칠 것이 있으면 그것이 먼저다.
    if (slot.combo && !note.cls) note.text = [COMBO_SHORT[slot.combo], note.text === "포효 키로 사용" ? "" : note.text].filter(Boolean).join(" · ");
    node.textContent = note.text;
    node.title = note.text;
    node.className = `sk2-sub ${note.cls}`;
  }

  function sk2Row(slot, data) {
    const index = slot.slotIndex;
    const gem = slot.occupied ? slot.gem : null;
    const selected = sk2Selected === index;
    const row = el("div", `sk2-row${gem ? "" : " is-empty"}${selected ? " is-selected" : ""}`);
    row.dataset.slot = String(index);
    row.classList.toggle("is-long-name", !!gem && gem.name.length > 9);
    row.appendChild(el("span", "sk2-slot-num", String(index + 1).padStart(2, "0")));
    row.appendChild(gem ? gemArt(gem) : window.poeGemArt.plus());
    const name = el("button", "sk2-name");
    name.type = "button";
    name.dataset.focus = `row:${index}`;
    name.setAttribute("aria-controls", "sk2-board sk2-side");
    name.setAttribute("aria-pressed", String(selected));
    if (gem) name.appendChild(el("span", "sk2-name-text", gem.name));
    const note = el("span");
    note.dataset.sk2Note = String(index);
    fillSk2RowNote(note, slot, data);
    name.appendChild(note);
    row.appendChild(name);
    if (gem) {
      const right = el("div", "sk2-row-right");
      if (slotReservable(slot)) right.appendChild(sk2Switch(slot, data, "sk2-switch", `switch:${index}`, s => s.cost === null ? [s.label] : [s.label, el("small", "", ` · ${s.cost}`)]));
      if (gem.socketCount > 0) {
        const children = gem.socketedGems || [];
        const dots = el("div", "sk2-dots");
        dots.title = `소켓 ${children.length} / ${gem.socketCount}`;
        for (let i = 0; i < gem.socketCount; ++i) {
          const child = children[i];
          dots.appendChild(el("i", !child ? "" : childProblem(slot, child, i) ? "is-filled is-inert" : "is-filled"));
        }
        right.appendChild(dots);
      }
      row.appendChild(right);
    }
    row.onclick = () => selectSk2Slot(index, data);
    return row;
  }

  function selectSk2Slot(slotIndex, data) {
    if (sk2Selected !== slotIndex) {
      sk2View = "sockets";
      clearSk2Notice();
    }
    sk2Selected = slotIndex;
    sk2Mode = "pick";
    renderSkills2(data);
  }

  // ---- 가운데: 고른 칸의 소켓과 수치 ----
  // 위에서 시계 방향으로 놓는 소켓 각도(도). 개수가 늘어도 이름 글이 서로 겹치지 않는 자리다.
  const SOCKET_ANGLES = [[], [0], [-44, 44], [-66, 0, 66], [-90, -30, 30, 90], [-96, -48, 0, 48, 96]];
  const SOCKET_RADIUS = 182;

  // 끼운 것이 제 몫을 못 하는 사유. 없으면 빈 문자열.
  function childProblem(slot, child, i) {
    if (child.hasTarget === false) return child.statusReason || "적용 대상 없음";
    if (child.reason) return child.reason;
    const view = child.kind === "nativeSpell" && isMetaSlot(slot) ? findMetaChildView(slot, child, i) : null;
    return view && !view.valid ? view.reason || "발동할 수 없음" : "";
  }

  function heldCost(slot, child) {
    if (child.kind === "support") return "";
    if (slot.gem?.gemId === "gem.Pounce" && child.computed) return formatSkillCost(child.computed, false);
    const price = child.shotCost;
    if (slot.gem?.gemId !== "gem.ProjectedMirage" || !slot.auraActive || !price ||
        !Number.isFinite(price.magicka) || !Number.isFinite(price.health)) return "";
    const parts = [];
    const amount = value => value < 0.01 ? "0.01 미만" : Math.round(value * 100) / 100;
    if (price.magicka > 0) parts.push("매지카 " + amount(price.magicka));
    if (price.health > 0) parts.push("생명력 " + amount(price.health));
    return parts.length ? "발사당 " + parts.join(" · ") : "발사 비용 없음";
  }

  function fillSocketNote(node, slot, child, i) {
    const problem = childProblem(slot, child, i);
    const view = child.kind === "nativeSpell" ? findMetaChildView(slot, child, i) : null;
    const cost = heldCost(slot, child);
    node.textContent = problem || (view ? `발동 피해 ×${view.damageScale}` : cost || child.effect || "");
    node.className = `sk2-node-note${problem ? " is-warn" : ""}`;
  }

  function sk2Ring(slot, data) {
    const gem = slot.gem;
    const children = gem?.socketedGems || [];
    const angles = SOCKET_ANGLES[Math.min(gem?.socketCount || 0, SOCKET_ANGLES.length - 1)];
    const at = angles.map(deg => [Math.sin(deg * Math.PI / 180), -Math.cos(deg * Math.PI / 180)]);
    const ring = el("div", `sk2-ring has-${angles.length}`);
    const svg = document.createElementNS(SVG_NS, "svg");
    svg.setAttribute("viewBox", "-230 -230 460 460");
    svg.setAttribute("class", "sk2-ring-lines");
    svg.setAttribute("aria-hidden", "true");
    const line = (d, cls) => {
      const path = document.createElementNS(SVG_NS, "path");
      path.setAttribute("d", d);
      path.setAttribute("class", cls);
      svg.appendChild(path);
    };
    const n = (value) => value.toFixed(1);
    if (angles.length) {
      const x = SOCKET_RADIUS * Math.sin(105 * Math.PI / 180);
      const y = -SOCKET_RADIUS * Math.cos(105 * Math.PI / 180);
      line(`M${n(-x)} ${n(y)}A${SOCKET_RADIUS} ${SOCKET_RADIUS} 0 1 1 ${n(x)} ${n(y)}`, "arc");
    }
    line("M-73 0a73 73 0 1 0 146 0a73 73 0 1 0-146 0", "halo");
    at.forEach(([x, y], i) => line(`M${n(x * 76)} ${n(y * 76)}L${n(x * 141)} ${n(y * 141)}`, children[i] ? "spoke" : "spoke is-open"));
    ring.appendChild(svg);

    const hub = el("div", "sk2-hub");
    hub.appendChild(gem ? gemArt(gem) : window.poeGemArt.plus());
    ring.appendChild(hub);
    at.forEach(([x, y], i) => {
      const child = children[i];
      const node = el("div", `sk2-node${angles[i] === 0 ? " is-top" : Math.abs(angles[i]) < 60 ? " is-inner" : ""}${angles[i] ? angles[i] < 0 ? " is-left" : " is-right" : ""}`);
      node.style.setProperty("--x", n(x * SOCKET_RADIUS));
      node.style.setProperty("--y", n(y * SOCKET_RADIUS));
      const btn = el("button", "sk2-socket");
      btn.type = "button";
      btn.dataset.focus = `socket:${i}`;
      const label = el("div", "sk2-node-label");
      if (child) {
        const bound = child.kind === "nativeSpell";
        btn.classList.add("is-filled");
        btn.appendChild(gemArt(child));
        const out = bound ? "누르면 연결을 풉니다. 언제든 다시 담을 수 있습니다." : "누르면 가방으로 돌려보냅니다.";
        btn.title = [childProblem(slot, child, i) || child.effect, out].filter(Boolean).join("\n");
        btn.setAttribute("aria-label", `소켓 ${i + 1} ${child.name} ${bound ? "연결 해제" : "빼기"}`);
        btn.onclick = () => sendSlotCommand({ op: "unsocket", slot: slot.slotIndex, spellIdx: -1, socketIdx: i, gemInstanceId: child.instanceId },
          child.kind !== "support" && slot.auraRequested && slotReservable(slot) && heldSkillLabel(slot)
            ? `${withObject(child.name)} 뺐습니다. 조건을 맞추면 자동으로 켜집니다.`
            : `${gem.name}에서 ${withObject(child.name)} 뺐습니다.`);
        label.appendChild(el("span", "sk2-node-name", child.name));
        const note = el("span");
        note.dataset.sk2Child = String(i);
        fillSocketNote(note, slot, child, i);
        label.appendChild(note);
      } else {
        // 넣는 자리는 늘 첫 빈 소켓이다(게임이 맨 뒤에 붙인다).
        const next = i === children.length;
        btn.classList.add(next ? "is-next" : "is-empty");
        btn.appendChild(window.poeGemArt.plus());
        btn.setAttribute("aria-label", `소켓 ${i + 1} 비어 있음`);
        btn.onclick = () => focusSk2List(data);
        if (next) label.appendChild(el("span", "sk2-node-name", "빈 소켓"));
      }
      node.append(btn, label);
      ring.appendChild(node);
    });
    return ring;
  }

  // 빈 소켓을 누르면 오른쪽 목록의 첫 후보로 옮긴다. 다른 것을 보고 있었으면 목록으로 되돌린다.
  function focusSk2List(data) {
    if (sk2Mode !== "pick") {
      sk2Mode = "pick";
      renderSkills2(data);
    }
    firstSk2Pick()?.focus({ preventScroll: true });
  }

  function firstSk2Pick() {
    return Array.from(sk2SideEl.querySelectorAll(".sk2-pick:not(.is-idle)")).find(b => b.offsetHeight > 0);
  }

  function sk2ViewList(slot) {
    const gem = slot.gem;
    const used = (gem.socketedGems || []).length;
    const views = [["sockets", gem.socketCount > 0 ? `소켓 ${used} / ${gem.socketCount}` : "소켓 없음"]];
    if (slot.nativeAttack?.comparison) views.push(["compare", "보조 비교"], ["record", "최근 발사"]);
    views.push(["detail", "자세히"]);
    return views;
  }

  function setSk2View(view, data) {
    sk2View = view;
    renderSkills2(data);
  }

  function sk2BoardTop(slot, data) {
    const top = el("div", "sk2-board-top");
    if (!slot.occupied) {
      top.appendChild(el("span", "sk2-board-hint", `칸 ${slot.slotIndex + 1}`));
      return top;
    }
    const views = sk2ViewList(slot);
    if (sk2View === "sockets" && !slot.nativeAttack?.comparison) {
      const hint = el("span", "sk2-board-hint", views[0][1]);
      if ((slot.gem.socketedGems || []).length) hint.appendChild(el("span", "sk2-board-tip", "끼운 젬을 누르면 빠집니다"));
      top.appendChild(hint);
    } else {
      const nav = el("div", "sk2-views");
      nav.setAttribute("role", "group");
      nav.setAttribute("aria-label", "가운데에 볼 것");
      for (const [view, label] of views) {
        const btn = el("button", "", label);
        btn.type = "button";
        btn.dataset.focus = `view:${view}`;
        btn.setAttribute("aria-pressed", String(sk2View === view));
        btn.onclick = () => setSk2View(view, data);
        nav.appendChild(btn);
      }
      top.appendChild(nav);
    }
    const out = el("button", "sk2-line-btn", "칸 비우기");
    out.type = "button";
    out.dataset.focus = "unequip";
    out.title = isNativeKind(slot.gem.kind) ? "연결을 풀고 보조 젬을 가방으로 돌려보냅니다." : "스킬 젬과 보조 젬을 가방으로 돌려보냅니다.";
    out.onclick = () => sendSlotCommand({ op: "unequip", slot: slot.slotIndex });
    top.appendChild(out);
    return top;
  }

  function sk2BoardTitle(slot) {
    const gem = slot.gem;
    const title = el("h2", "sk2-board-title", gem.name);
    const kind = skillKindLabel(gem);
    title.appendChild(el("small", "", isNativeKind(gem.kind) ? kind : `${gemLevelLabel(gem)} · ${kind}`));
    return title;
  }

  // 가운데 한 줄의 글. 방금 한 조작의 결과, 고쳐야 할 것, 지금 상태, 안내 순서로 하나만 보인다.
  function sk2Status(slot, data) {
    if (sk2Notice?.slot === slot.slotIndex) {
      const { before, text } = sk2Notice;
      const same = before && slot.occupied && slot.gem.gemId === before.gemId;
      return { text, changes: same ? figureChanges(before.figures, sk2Figures(slot, data)).slice(0, 3) : [] };
    }
    if (sk2Peek) return { text: sk2Peek };
    if (sk2SlotError?.slot === slot.slotIndex) return { text: sk2SlotError.message, warn: true };
    if (!slot.occupied) return { text: "오른쪽에서 이 칸에 넣을 스킬을 고르세요." };
    const gem = slot.gem;
    if (gem.reason) return { text: gem.reason, warn: true };
    if (slot.computed?.requirementMet === false)
      return { text: data.enforceGemRequirements === false ? "요구치 미달" : "요구치 미달 · 쓸 수 없음", warn: true };
    if (slot.combo && slot.nativeAttack && !slot.nativeAttack.hooksMissing)
      return { text: `${COMBO_INPUTS[slot.combo]}을 누르면 다음 ${skillInputLabel(gem, slot.nativeAttack.input) || "공격"} 한 번이 이 스킬로 나갑니다.` };
    const attack = nativeAttackStatus(slot);
    if (attack) return attack;
    if (gem.gemId === "gem.Pounce") {
      const mark = gem.socketedGems?.find(ch => ch.kind !== "support");
      if (mark?.reason) return { text: mark.reason + " · 급습만 사용하고 징표는 걸지 않습니다.", warn: true };
      return { text: mark ? "포효 키로 급습하면 담은 징표를 겁니다." : "포효 키로 급습하면 포식자의 징표를 겁니다." };
    }
    if (slot.combo && slot.powerSlot) return { text: `${COMBO_INPUTS[slot.combo]}으로 사용` };
    if (slot.powerSlot && !slotReservable(slot)) return { text: gem.gemId === "gem.Sandblast" ? "검을 들고 영광을 모은 뒤 포효 키로 사용" : "파워로 장착한 뒤 포효 키로 사용" };
    const held = heldSkillLabel(slot);
    if (held) {
      const filled = (gem.socketedGems || []).find(ch => ch.kind !== "support");
      if (!filled) {
        if ((gem.socketedGems || []).length >= gem.socketCount) return { text: "보조 젬을 하나 빼고 스킬 젬을 담으세요.", warn: true };
        if (slot.auraRequested) return { text: held === "저주" ? "저주를 담고 조건을 충족하면 자동으로 켜집니다." :
          "공격을 담고 무기와 정신력 조건을 맞추면 자동으로 켜집니다.", warn: true };
        return { text: held === "저주" ? "절망이나 원소 약화 젬을 하나 담으세요." : "신기루가 쓸 활·석궁 공격 젬을 하나 담으세요.", warn: true };
      }
      if (filled.reason) return { text: filled.reason, warn: true };
      if (missingHeldSkill(slot) || slot.auraWeaponUnmet || slot.ifOn?.weaponBlocked)
        return { text: sk2SwitchState(slot, data).title, warn: true };
      if (slot.auraActive && held === "공격" && slot.skillState?.known) {
        const state = slot.skillState;
        if (state.active > 0) return { text: "신기루가 담은 공격을 사용 중입니다." };
        if (state.remaining > 0) return { text: "재사용 대기가 끝나면 다시 질주하세요." };
        if (state.sprinting) return { text: "질주를 멈췄다가 다시 시작하면 소환합니다." };
        return { text: "무기를 꺼내고 적 가까이에서 질주를 시작하세요." };
      }
      if (!slot.auraActive) return { text: slot.auraRequested ? "정신력과 장비, 요구치를 확인하세요." : "스킬을 켜면 담은 젬이 발동합니다." };
      return { text: held === "저주" ? "주변 적에게 담은 저주를 적용합니다." : "신기루가 담긴 공격을 사용합니다." };
    }
    if (slot.meta) {
      const m = slot.meta;
      if (m.pending) return { text: PENDING_TEXT };
      if (!m.valuesLoaded) return { text: "수치를 읽지 못해 발동하지 않습니다.", warn: true };
      if (!(gem.socketedGems || []).some(ch => ch.kind === "nativeSpell")) return { text: "담긴 주문이 없어 발동하지 않습니다.", warn: true };
      return { text: slot.auraActive ? "발동 대기" : "켜면 에너지를 모읍니다." };
    }
    const free = gem.socketCount > (gem.socketedGems || []).length;
    if (slotReservable(slot)) return { text: free || !slot.auraActive ? "" : "소켓이 모두 찼습니다." };
    if (free) return { text: "왼쪽에서 스킬을 고른 뒤, 오른쪽에서 보조 젬을 누르세요." };
    return { text: gem.socketCount > 0 ? "소켓이 모두 찼습니다. 끼운 젬을 누르면 빠집니다." : "" };
  }

  function fillSk2Status(node, slot, data) {
    const status = sk2Status(slot, data);
    node.textContent = status.text;
    node.className = `sk2-status${status.warn ? " is-warn" : ""}`;
    for (const change of status.changes || []) node.appendChild(el("b", "", change));
  }

  function sk2AssignText(slot) {
    const na = slot.nativeAttack;
    if (na.sneakSnipe) return "서 있을 때는 기본 활 스킬, 은신할 때는 이 칸의 저격을 사용합니다.";
    return na.assigned
      ? `이 칸을 ${skillInputLabel(slot.gem, na.input)}에 직접 배정했습니다.`
      : `배정할 수 있는 칸이 ${na.candidates}개입니다. 자동 배정은 ${na.input === "bowRelease" ? "현재 무기에 맞는 칸 중 " : ""}번호가 가장 낮은 칸을 사용합니다.`;
  }

  // 같은 공격을 여러 칸에 연결했을 때만 어느 칸이 맡을지 고른다. 하나뿐이면 그 칸이 늘 맡는다.
  function sk2AssignButton(slot) {
    const na = slot.nativeAttack;
    if (!na || !na.input || !(na.candidates > 1 || na.assigned)) return null;
    const btn = el("button", "sk2-line-btn sk2-assign", na.assigned ? "자동 배정으로" : "이 칸에 배정");
    btn.type = "button";
    btn.dataset.focus = "assign";
    btn.title = sk2AssignText(slot);
    btn.onclick = () => sendSlotCommand({ op: na.assigned ? "clearInput" : "assignInput", slot: slot.slotIndex, input: na.input });
    return btn;
  }

  // 포효 키를 누른 채 쓰는 자리(결정 595·596). 파워는 바로 나가고, 공격과 활은 다음 한 번을 맡는다.
  const COMBO_SHORT = { comboLeft: "포효 + 왼손", comboRight: "포효 + 오른손" };
  const COMBO_INPUTS = { comboLeft: "포효 키 + 왼손 공격", comboRight: "포효 키 + 오른손 공격" };

  function sk2ComboPick(slot, data) {
    if (slot.combo === undefined) return null;
    const box = el("div", "sk2-combo");
    box.setAttribute("role", "group");
    box.setAttribute("aria-label", "사용 버튼");
    box.appendChild(el("span", "sk2-key", "사용 버튼"));
    const usual = slot.nativeAttack ? skillInputLabel(slot.gem, slot.nativeAttack.input) || "공격" : "포효 키";
    for (const input of ["", ...Object.keys(COMBO_INPUTS)]) {
      const on = slot.combo === input;
      const btn = el("button", `sk2-line-btn${on ? " is-on" : ""}`, input ? COMBO_SHORT[input] : usual);
      // 고르면 그 칸에서 옮겨 온다.
      const other = input && !on ? (data.slots || []).find(s => s.combo === input) : null;
      if (other) btn.appendChild(el("small", "", ` ${String(other.slotIndex + 1).padStart(2, "0")}`));
      btn.type = "button";
      btn.dataset.focus = `combo-${input || "usual"}`;
      btn.setAttribute("aria-pressed", String(on));
      btn.title = !input ? "처음 정해진 버튼으로 씁니다."
        : slot.nativeAttack ? "포효 키를 누른 채 그 손의 공격 버튼을 누르면 다음 공격 한 번을 이 스킬로 냅니다. 한 번 더 누르면 그만둡니다."
        : "포효 키를 누른 채 그 손의 공격 버튼을 누르면 파워로 장착하지 않아도 나갑니다. 포효를 장착한 동안에는 쓸 수 없습니다.";
      if (other) btn.title = `지금은 칸 ${other.slotIndex + 1}의 ${other.gem.name}에 쓰고 있습니다. 누르면 이 스킬로 바꿉니다.`;
      btn.onclick = () => {
        if (!on) sendSlotCommand(input ? { op: "assignInput", slot: slot.slotIndex, input } : { op: "clearInput", slot: slot.slotIndex, input: slot.combo });
      };
      box.appendChild(btn);
    }
    return box;
  }

  function sk2ActionLine(slot, data) {
    const line = el("div", "sk2-act");
    if (slot.occupied) {
      if (slotReservable(slot)) {
        line.appendChild(sk2Switch(slot, data, "sk2-toggle", "toggle",
          s => s.cost === null ? [s.label] : [`${s.state === "off" ? "켜기" : s.label} · 정신력 ${s.cost}`]));
      }
      const combo = sk2ComboPick(slot, data);
      if (combo) line.appendChild(combo);
      else if (slot.powerSlot) line.appendChild(el("span", "sk2-key", "포효 키로 사용"));
      const assign = slot.combo ? null : sk2AssignButton(slot);
      if (assign) line.appendChild(assign);
    }
    const status = el("p");
    status.dataset.sk2Status = "";
    status.setAttribute("role", "status");
    fillSk2Status(status, slot, data);
    line.appendChild(status);
    return line;
  }

  function fillSk2Readout(node, slot, data) {
    node.textContent = "";
    for (const f of sk2Figures(slot, data).filter(f => f.main).slice(0, 4)) {
      const cell = el("div", "sk2-figure");
      cell.appendChild(el("span", "sk2-figure-k", f.label));
      cell.appendChild(el("strong", f.value.length > 9 ? "is-long" : "", f.value));
      node.appendChild(cell);
    }
  }

  function fillSk2Table(node, slot, data) {
    node.textContent = "";
    for (const f of sk2Figures(slot, data)) {
      const pair = el("div", "sk2-table-row");
      pair.append(el("span", "sk2-table-k", f.label), el("span", "sk2-table-v", f.value));
      node.appendChild(pair);
    }
  }

  function sk2GemHelp(gem, data) {
    if (gem.gemId === "gem.ManaRemnants" && data.stats?.bloodMagic)
      return "피의 마법으로 마나가 없습니다. 정신력을 예약하면 잔류물을 주워 습득 효과만 발동할 수 있습니다.";
    return gem.help || "";
  }

  // 설명 전문, 모든 수치, 실행 상태, 끼운 젬의 설명. 가운데 고리 자리를 대신한다.
  function sk2DetailView(slot, data) {
    const gem = slot.gem;
    const box = el("div", "sk2-detail");
    box.appendChild(sk2BoardTitle(slot));
    const help = sk2GemHelp(gem, data);
    if (help) {
      // 표의 수치는 보조·패시브까지 넣은 값이라, 설명의 숫자가 젬 기본값임을 알린다.
      const base = gem.kind !== "nativeAttack" && /\d/.test(help) ? " 설명의 숫자는 젬 기본값입니다." : "";
      box.appendChild(el("p", "sk2-help", help + base));
    }
    const table = el("div", "sk2-table");
    table.dataset.sk2Table = "";
    fillSk2Table(table, slot, data);
    box.appendChild(table);
    if (gem.gemId === "gem.FrostBomb")
      box.appendChild(el("p", "sk2-help", "동시에 한 개만 놓을 수 있습니다. 폭발 전에 다시 쓰면 이전 폭탄이 사라집니다."));
    if (slot.nativeAttack?.input && (slot.nativeAttack.candidates > 1 || slot.nativeAttack.assigned))
      box.appendChild(el("p", "sk2-help", sk2AssignText(slot)));
    if (slot.meta || slot.buff) {
      const rt = el("div", "sk2-detail-runtime");
      rt.dataset.runtimeSlot = String(slot.slotIndex);
      fillSlotRuntime(rt, slot);
      box.appendChild(rt);
    }
    (gem.socketedGems || []).forEach((child, i) => {
      const line = el("div", "sk2-detail-child");
      line.appendChild(gemArt(child));
      const body = el("div");
      const name = el("strong", "", child.name);
      body.appendChild(name);
      if (child.kind === "nativeSpell") {
        const status = el("p", "sk2-help");
        status.dataset.runtimeChild = `${slot.slotIndex}:${i}`;
        fillMetaChildStatus(status, slot, child, i);
        body.appendChild(status);
      } else {
        const problem = childProblem(slot, child, i);
        if (problem) body.appendChild(el("p", "sk2-help runtime-error", problem));
      }
      if (child.help) body.appendChild(el("p", "sk2-help", child.help));
      line.appendChild(body);
      box.appendChild(line);
    });
    return box;
  }

  function renderSk2Board(slot, data) {
    sk2Board.textContent = "";
    sk2Board.className = `sk2-board view-${sk2View}`;
    sk2Board.appendChild(sk2BoardTop(slot, data));
    if (sk2View === "compare") {
      sk2Board.appendChild(bowComparison(slot, data));
      return;
    }
    if (sk2View === "record") {
      sk2Board.appendChild(bowRecord(slot.nativeAttack.lastShot));
      return;
    }
    if (sk2View === "detail") {
      sk2Board.appendChild(sk2DetailView(slot, data));
      return;
    }
    sk2Board.appendChild(sk2Ring(slot, data));
    if (!slot.occupied) {
      sk2Board.appendChild(el("h2", "sk2-board-title", "비어 있는 칸"));
      sk2Board.appendChild(el("p", "sk2-board-help", "스킬 젬을 넣거나, 익힌 마법과 스카이림 공격을 연결할 수 있습니다."));
      sk2Board.appendChild(sk2ActionLine(slot, data));
      return;
    }
    sk2Board.appendChild(sk2BoardTitle(slot));
    sk2Board.appendChild(el("p", "sk2-board-help", sk2GemHelp(slot.gem, data) || (slot.gem.tags || []).join(" · ")));
    sk2Board.appendChild(sk2ActionLine(slot, data));
    const readout = el("div", "sk2-readout");
    readout.dataset.sk2Readout = "";
    fillSk2Readout(readout, slot, data);
    sk2Board.appendChild(readout);
    const foot = el("div", "sk2-board-foot");
    if (!slot.nativeAttack?.comparison) {
      const more = el("button", "sk2-more", "자세히");
      more.type = "button";
      more.dataset.focus = "view:detail";
      more.onclick = () => setSk2View("detail", data);
      foot.appendChild(more);
    }
    sk2Board.appendChild(foot);
  }

  // 게임이 0.25초마다 보내는 실행 상태는 글자만 바꾼다. 단추를 새로 만들지 않아 초점과 누르던 조작이 남는다.
  function refreshSk2Runtime(slot, data) {
    const note = sk2Rows.querySelector(`[data-sk2-note="${slot.slotIndex}"]`);
    if (note) fillSk2RowNote(note, slot, data);
    if (sk2Selected !== slot.slotIndex) return;
    for (const [key, fill] of [["status", fillSk2Status], ["readout", fillSk2Readout], ["table", fillSk2Table]]) {
      const node = sk2Board.querySelector(`[data-sk2-${key}]`);
      if (node) fill(node, slot, data);
    }
    (slot.gem.socketedGems || []).forEach((child, i) => {
      const node = child.kind === "nativeSpell" && sk2Board.querySelector(`[data-sk2-child="${i}"]`);
      if (node) fillSocketNote(node, slot, child, i);
    });
    const bow = sk2Board.querySelector(".bow-state");
    if (bow) {
      const status = nativeAttackStatus(slot);
      bow.textContent = status.text;
      bow.classList.toggle("warn", status.warn);
    }
  }

  // ---- 오른쪽: 고른 칸에 넣을 수 있는 것 ----
  // 칸이나 넣을 것의 종류가 바뀌면 처음 쪽으로 돌아간다. 빈 칸은 가진 스킬 젬이 있으면 그것부터,
  // 메타 젬은 담긴 주문이 없으면 담을 주문부터 보인다(결정 299·308).
  function sk2ListFor(slot, data) {
    const items = data.inventory || [];
    const spells = data.nativeSpells || [];
    const owned = (support) => items.reduce((sum, i) => (i.kind === "support") === support ? sum + (i.count || 1) : sum, 0);
    const supports = { key: "gems", label: "보조 젬", count: owned(true) };
    const held = heldSkillLabel(slot);
    const kind = !slot.occupied ? "equip" : held ? "linked" : isMetaSlot(slot) ? "meta" : "support";
    const sources = kind === "equip" ? [
      { key: "gems", label: "스킬 젬", count: owned(false) },
      { key: "nativeSpells", label: "원본 주문", count: spells.length },
      { key: "nativeAttacks", label: "원본 공격", count: (data.nativeAttacks || []).length }
    ] : kind === "linked" ? [{ key: "linked", label: `담을 ${held}`,
      count: items.reduce((n, item) => n + (heldSkillCandidate(item, slot.slotIndex) ? item.count || 1 : 0), 0) }, supports]
    : kind === "meta" ? [{ key: "nativeSpells", label: "담을 주문",
      count: spells.filter(sp => sp.metaChecks?.some(c => c.slot === slot.slotIndex && c.ok)).length }, supports] : [supports];
    const parent = slot.gem?.gemId;
    const hasSkill = kind === "linked" && !!slot.gem.socketedGems?.some(ch => ch.kind !== "support");
    if (sk2List.slot !== slot.slotIndex || sk2List.kind !== kind || sk2List.parent !== parent || sk2List.hasSkill !== hasSkill) {
      let source = sources[0].key;
      if (kind === "equip" && !sources[0].count && sources[1].count) source = "nativeSpells";
      if (kind === "meta" && slot.gem.socketedGems?.some(ch => ch.kind === "nativeSpell")) source = "gems";
      if (hasSkill) source = "gems";
      sk2List = { slot: slot.slotIndex, kind, parent, hasSkill, source, page: 0 };
    }
    return sources;
  }

  // 같은 젬이 여러 개면 한 줄로 묶는다. 소켓에 무언가 들어 있는 스킬 젬은 서로 다르므로 묶지 않는다.
  // 보조 젬은 레벨이 하나뿐이라, 한 번 끼웠던 것(tracked)과 새것을 가르지 않고 레벨도 적지 않는다.
  // 1.0에서 하나로 합쳐진 원소 관통 셋처럼, 젬 번호가 달라도 이름과 효과가 같으면 같은 젬으로 본다.
  function groupGems(items) {
    const groups = new Map();
    for (const item of items) {
      const key = item.kind === "support" ? [item.name, item.effect || item.help, item.level, item.quality || 0].join("|") : [item.gemId, item.level, item.effectiveLevel, item.quality, item.tracked, item.socketCount,
        item.socketedCount ? item.uniqueId : ""].join("|");
      const group = groups.get(key);
      if (group) group.count += item.count || 1;
      else groups.set(key, { key, item, count: item.count || 1 });
    }
    return [...groups.values()];
  }

  function gemEntry({ key, item, count }) {
    const kind = item.kind === "support" ? "" : skillKindLabel(item);
    return {
      key, gem: item, name: item.name, level: item.tracked && item.kind !== "support" ? gemLevelLabel(item) : "", count,
      tag: item.socketCount > 0 ? `${kind} · 소켓 ${item.socketedCount || 0}/${item.socketCount}` : kind,
      help: item.help, effect: item.effect, ok: !item.reason, reason: item.reason || ""
    };
  }

  function sk2Entries(slot, data) {
    const index = slot.slotIndex;
    const { kind, source } = sk2List;
    if (source === "nativeAttacks") {
      return (data.nativeAttacks || []).map(at => ({
        key: at.bindingId, gem: { gemId: at.bindingId, kind: "nativeAttack" }, name: at.name, help: at.description, ok: true,
        tag: at.boundSlots?.length ? `칸 ${at.boundSlots.map(b => b + 1).join("·")}에 연결됨` : "", action: "연결",
        onPick: () => sendSlotCommand({ op: "bindNativeAttack", slot: index, bindingId: at.bindingId },
          `칸 ${index + 1}에 ${withObject(at.name)} 연결했습니다.`)
      }));
    }
    if (source === "nativeSpells") {
      const full = kind === "meta" && slot.gem.socketedGems.length >= slot.gem.socketCount;
      return (data.nativeSpells || []).filter(sp => nativeSpellFilter === "projectile" ? sp.isProjectile
        : nativeSpellFilter === "area" ? sp.isArea : true).map(sp => {
        const linked = [];
        if (sp.boundSlot >= 0) linked.push(`칸 ${sp.boundSlot + 1}`);
        if (sp.metaSlots?.length) linked.push(`메타 ${sp.metaSlots.map(m => m + 1).join("·")}`);
        const held = kind === "meta" ? slot.gem.socketedGems.filter(ch => ch.gemId === sp.bindingId).length : 0;
        const check = kind !== "meta" ? { ok: !(sp.boundSlot >= 0), reason: `이미 칸 ${sp.boundSlot + 1}에 연결한 주문입니다.` } : sp.metaChecks?.find(c => c.slot === index)
          || { ok: false, reason: "이 메타 칸의 판정을 받지 못했습니다. 패널을 다시 열어 주세요." };
        return {
          key: sp.bindingId, gem: { gemId: sp.bindingId, kind: "nativeSpell", tags: sp.tags }, name: sp.name,
          help: (sp.tags || []).slice(0, 3).join(" · "), tag: held ? `이 젬에 ${held}개 담김` : linked.length ? `${linked.join(", ")}에 연결됨` : sp.school || "",
          ok: Boolean(check.ok), reason: check.reason || "", full, action: kind === "meta" ? "담기" : "연결",
          onPick: () => kind === "meta"
            ? sendSlotCommand({ op: "bindNativeSpellInMeta", slot: index, bindingId: sp.bindingId }, `${slot.gem.name}에 ${withObject(sp.name)} 담았습니다.`)
            : sendSlotCommand({ op: "bindNativeSpell", slot: index, bindingId: sp.bindingId }, `칸 ${index + 1}에 ${withObject(sp.name)} 연결했습니다.`)
        };
      });
    }
    const equip = kind === "equip";
    const full = !equip && (slot.gem.socketedGems || []).length >= slot.gem.socketCount;
    return groupGems((data.inventory || []).filter(item => source === "linked"
      ? heldSkillCandidate(item, index) : (item.kind === "support") !== equip)).map(group => {
      const { item } = group;
      const entry = gemEntry(group);
      const send = { slot: index, gemId: item.gemId, ownerFormId: item.ownerFormId || 0, uniqueId: item.uniqueId || 0 };
      entry.action = equip ? "넣기" : "끼우기";
      if (equip) {
        entry.onPick = () => sendSlotCommand({ op: "equip", ...send }, `칸 ${index + 1}에 ${withObject(item.name)} 넣었습니다.`);
        return entry;
      }
      entry.full = full;
      const check = item.slotChecks?.find(c => c.slot === index);
      if (entry.ok && kind === "linked" && !check) Object.assign(entry, { ok: false, reason: "장착 가능 여부를 확인하지 못했습니다." });
      else if (entry.ok && kind === "meta" && item.metaBlock) Object.assign(entry, { ok: false, reason: item.metaBlock });
      else if (entry.ok && check && !check.ok) Object.assign(entry, { ok: false, reason: check.reason || "이 스킬과 호환되지 않습니다." });
      if (entry.ok && check?.note) entry.note = `끼워도 효과 없음 · ${check.note}`;
      if (entry.ok && !entry.note) Object.assign(entry, { gains: socketGains(slot, check?.next, data), note: check?.partNote });
      entry.onPick = () => sendSlotCommand({ op: "socket", spellIdx: -1, ...send }, `${slot.gem.name}에 ${withObject(item.name)} 끼웠습니다.`);
      return entry;
    });
  }

  // 목록 한 줄. 넣을 수 없는 것은 설명 대신 이유를 보인다. 줄이 많으면 설명을 짧은 효과로 바꿔 한 줄로 줄인다(is-dense).
  // 좁아서 짧은 효과만 적은 줄과 못 끼우는 줄은, 올리거나 초점을 두면 전체 설명을 가운데 한 줄에 보인다.
  function peekSk2(slot, data, btn, help) {
    const show = (on) => {
      const text = on && !Array.from(btn.querySelectorAll(".sk2-pick-help")).some(p => p.offsetHeight) ? help : "";
      const node = sk2Board.querySelector("[data-sk2-status]");
      if (!node || text === sk2Peek) return;
      sk2Peek = text;
      sk2Board.classList.toggle("is-peek", Boolean(text));
      fillSk2Status(node, slot, data);
    };
    btn.onmouseenter = btn.onfocus = () => show(true);
    btn.onmouseleave = btn.onblur = () => show(false);
  }

  function sk2PickRow(entry) {
    const btn = el("button", `sk2-pick${entry.ok ? entry.full ? " is-full" : "" : " is-blocked"}`);
    btn.type = "button";
    btn.dataset.focus = `pick:${entry.key}`;
    btn.appendChild(gemArt(entry.gem));
    const body = el("div", "sk2-pick-body");
    const top = el("div", "sk2-pick-top");
    top.appendChild(el("strong", "", entry.name));
    if (entry.level) top.appendChild(el("small", "", entry.level));
    if (entry.count > 1) top.appendChild(el("small", "sk2-pick-count", `×${entry.count}`));
    if (entry.tag) top.appendChild(el("small", "sk2-pick-tag", entry.tag));
    const usable = entry.ok && entry.onPick && !entry.full;
    if (usable) top.appendChild(el("span", "sk2-pick-do", entry.action));
    body.appendChild(top);
    if (!entry.ok) {
      body.appendChild(el("p", "sk2-pick-reason", entry.reason || "이 자리에 넣을 수 없습니다."));
    } else {
      if (entry.help) body.appendChild(el("p", entry.effect ? "sk2-pick-help" : "", entry.help));
      if (entry.effect) body.appendChild(el("p", "sk2-pick-effect", entry.effect));
      if (entry.note) body.appendChild(el("p", `sk2-pick-note${entry.gains?.length ? " is-part" : ""}`, entry.note));
      if (entry.gains?.length && !entry.full) {
        const gain = el("p", "sk2-pick-gain");
        gain.appendChild(el("span", "", "장착 시"));
        for (const change of entry.gains.slice(0, 3)) gain.appendChild(el("b", "", change));
        body.appendChild(gain);
      }
    }
    btn.appendChild(body);
    // 쓸 수 없는 줄도 설명은 봐야 하므로 disabled로 막지 않는다. disabled 단추에는 마우스 신호가 오지 않는다.
    if (usable) {
      btn.onclick = entry.onPick;
    } else {
      btn.classList.add("is-idle");
      btn.setAttribute("aria-disabled", "true");
      btn.tabIndex = -1;
    }
    if (entry.effect) peekSk2(lastPanelData.slots[sk2Selected], lastPanelData, btn, entry.help);
    return btn;
  }

  function sk2SideHead(title, note) {
    const head = el("div", "sk2-side-head");
    head.appendChild(el("h2", "sk2-side-title", title));
    if (note) head.appendChild(el("span", "sk2-side-note", note));
    sk2SideEl.appendChild(head);
    return head;
  }

  // 넣을 수 있는 것을 앞에 두고, 넘치면 스크롤 대신 쪽으로 나눈다. 나누는 일은 높이를 재는 fitSk2List가 한다.
  function appendSk2List(entries, empty) {
    const list = el("div", "sk2-pick-list");
    if (!entries.length) list.appendChild(el("p", "sk2-empty-note", empty));
    for (const ok of [true, false]) {
      for (const entry of entries) if (entry.ok === ok) list.appendChild(sk2PickRow(entry));
    }
    const nav = el("div", "sk2-pages hidden");
    const turn = (step) => {
      sk2List.page += step;
      fitSk2List();
    };
    for (const [label, step] of [["이전", -1], ["다음", 1]]) {
      const btn = el("button", "sk2-line-btn", label);
      btn.type = "button";
      btn.dataset.focus = `page:${step}`;
      btn.onclick = () => turn(step);
      nav.appendChild(btn);
    }
    nav.insertBefore(el("span"), nav.lastChild);
    let turned = 0;
    list.addEventListener("wheel", (e) => {
      if (nav.classList.contains("hidden") || !e.deltaY) return;
      e.preventDefault();
      const next = nav.querySelector(`[data-focus="page:${Math.sign(e.deltaY)}"]`);
      const now = Date.now();
      if (next.disabled || now - turned < 140) return;
      turned = now;
      next.click();
    }, { passive: false });
    sk2SideEl.append(list, nav);
  }

  function fitSk2List() {
    const list = sk2SideEl.querySelector(".sk2-pick-list");
    if (!list || !list.clientHeight) return; // 패널이 숨어 있으면 잴 수 없다. 열 때 다시 그린다.
    const nav = list.nextElementSibling;
    const rows = Array.from(list.children);
    for (const row of rows) row.classList.remove("hidden");
    nav.classList.add("hidden");
    list.classList.remove("is-dense");
    if (list.scrollHeight <= list.clientHeight) return;
    list.classList.add("is-dense");
    if (list.scrollHeight <= list.clientHeight) return;
    nav.classList.remove("hidden");
    const room = list.clientHeight;
    const pages = [[]];
    let used = 0;
    rows.forEach((row, i) => {
      const height = row.offsetHeight;
      if (used + height > room && pages[pages.length - 1].length) {
        pages.push([]);
        used = 0;
      }
      pages[pages.length - 1].push(i);
      used += height;
    });
    sk2List.page = Math.min(pages.length - 1, Math.max(0, sk2List.page));
    const shown = pages[sk2List.page];
    rows.forEach((row, i) => row.classList.toggle("hidden", !shown.includes(i)));
    const [prev, label, next] = nav.children;
    prev.disabled = sk2List.page === 0;
    next.disabled = sk2List.page === pages.length - 1;
    label.textContent = `${sk2List.page + 1} / ${pages.length}쪽`;
  }

  function renderSk2Pick(slot, data) {
    const sources = sk2ListFor(slot, data);
    const { kind, source } = sk2List;
    const count = sources.find(s => s.key === source).count;
    const free = slot.occupied && (slot.gem.socketedGems || []).length < slot.gem.socketCount;
    if (kind === "equip") sk2SideHead(`칸 ${slot.slotIndex + 1}에 넣을 스킬`, "누르면 바로 들어갑니다");
    else sk2SideHead(source === "gems" ? `가방의 보조 젬 ${count}개` : `담을 ${heldSkillLabel(slot) || "주문"} ${count}개`,
      free ? (source === "gems" ? "누르면 빈 소켓에 장착" : "누르면 빈 소켓에 담김") : slot.gem.socketCount > 0 ? "빈 소켓이 없습니다" : "보조 소켓 없음");
    if (sources.length > 1) {
      const tabs = el("div", "sk2-tabs");
      for (const s of sources) {
        const tab = el("button", "sk2-tab", s.label);
        tab.type = "button";
        tab.dataset.focus = `source:${s.key}`;
        tab.setAttribute("aria-pressed", String(s.key === source));
        tab.appendChild(el("span", "sk2-tab-count", String(s.count)));
        tab.onclick = () => {
          Object.assign(sk2List, { source: s.key, page: 0 });
          renderSkills2(data);
        };
        tabs.appendChild(tab);
      }
      if (source === "nativeSpells") {
        const next = { all: "projectile", projectile: "area", area: "all" }[nativeSpellFilter];
        const chip = el("button", "sk2-line-btn sk2-filter", { all: "전체", projectile: "투사체만", area: "범위만" }[nativeSpellFilter]);
        chip.type = "button";
        chip.dataset.focus = "filter";
        chip.title = "누를 때마다 전체, 투사체만, 범위만으로 바뀝니다.";
        chip.onclick = () => {
          nativeSpellFilter = next;
          sk2List.page = 0;
          renderSkills2(data);
        };
        tabs.appendChild(chip);
      }
      sk2SideEl.appendChild(tabs);
    }
    appendSk2List(sk2Entries(slot, data),
      source === "nativeAttacks" ? "연결할 수 있는 원본 공격이 없습니다."
        : source === "nativeSpells" ? (count ? "이 조건에 맞는 주문이 없습니다." : "익힌 스카이림 마법이 없습니다. 주문서를 읽어 배우면 여기에 나옵니다.")
        : source === "linked" && heldSkillLabel(slot) === "징표" ? "저격수의 징표나 동결의 징표가 없습니다. 비워 두면 포식자의 징표를 사용합니다."
        : source === "linked" ? (heldSkillLabel(slot) === "저주" ? "가방에 절망이나 원소 약화 젬이 없습니다." : "가방에 신기루가 쓸 수 있는 활·석궁 공격 젬이 없습니다.")
        : kind === "equip" ? "가방에 넣을 스킬 젬이 없습니다. 미가공 젬을 새기면 생깁니다."
        : "가방에 보조 젬이 없습니다. 미가공 보조 젬을 새기면 생깁니다.");
    renderSk2Foot(data);
  }

  function renderSk2Foot(data) {
    const foot = el("div", "sk2-foot");
    const open = (mode, label, count) => {
      const btn = el("button", `sk2-entry-btn is-${mode}`);
      btn.type = "button";
      btn.dataset.focus = `open:${mode}`;
      btn.append(el("span", "", label), el("span", "", `${count}개`));
      btn.onclick = () => openSk2Mode(mode, data);
      foot.appendChild(btn);
    };
    // 미가공 젬이 없으면 들어갈 곳도 없으므로 입구를 그리지 않는다(U3).
    const uncut = (data.uncutGems || []).reduce((sum, s) => sum + (Number(s.count) || 0), 0);
    if (uncut > 0) open("uncut", "미가공 젬 새기기", uncut);
    open("bag", "가방 전체", (data.inventory || []).reduce((sum, i) => sum + (i.count || 1), 0));
    sk2SideEl.appendChild(foot);
  }

  function openSk2Mode(mode, data) {
    sk2Mode = mode;
    sk2List.page = 0;
    renderSkills2(data);
  }

  function sk2BackHead(title, data) {
    const back = el("button", "sk2-close", "×");
    back.type = "button";
    back.dataset.focus = "close";
    back.setAttribute("aria-label", "닫고 넣을 것 목록으로");
    back.onclick = () => openSk2Mode("pick", data);
    sk2SideHead(title).appendChild(back);
  }

  function renderSk2Bag(data) {
    sk2BackHead("가방의 젬", data);
    appendSk2List(groupGems(data.inventory || []).map(gemEntry), "가방에 젬이 없습니다. 미가공 젬을 새기면 생깁니다.");
  }

  function renderSk2Stats(data) {
    sk2BackHead("전체 능력치", data);
    const grid = el("div", "sk2-kv sk2-kv-stats");
    renderStats(data, grid);
    sk2SideEl.appendChild(grid);
  }

  // 창 맨 아래 한 줄. 자주 보는 능력치만 두고 나머지는 오른쪽 열에 편다.
  function renderSk2Strip(data) {
    sk2Strip.textContent = "";
    const s = data.stats;
    if (!s) return;
    for (const [label, value, minor] of [
      ["힘", s.str, 1], ["민첩", s.dex, 1], ["지능", s.intel, 1], ["생명력", s.poeMaxLife], ["최대 PoE 마나", s.poeMaxMana],
      ["에너지 보호막", s.esMax], ["방어도", s.armour, 1], ["회피", s.evasion, 1],
      ["화염", `${s.fireResist}%`], ["냉기", `${s.coldResist}%`], ["번개", `${s.lightningResist}%`], ["카오스", `${s.chaosResist}%`]
    ]) {
      const item = el("span", minor ? "is-minor" : "", label);
      item.appendChild(el("b", "", String(value ?? 0)));
      sk2Strip.appendChild(item);
    }
    const all = el("button", "sk2-more", "전체 능력치");
    all.type = "button";
    all.dataset.focus = "open:stats";
    all.setAttribute("aria-pressed", String(sk2Mode === "stats"));
    all.onclick = () => openSk2Mode(sk2Mode === "stats" ? "pick" : "stats", data);
    sk2Strip.appendChild(all);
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

  function bowComparison(slot, data) {
    const menu = slot.nativeAttack.comparison;
    const box = el("section", "bow-compare");
    box.setAttribute("aria-label", "활 보조 비교");
    box.tabIndex = -1;
    const status = nativeAttackStatus(slot);
    const content = el("div", "bow-content");
    const state = el("div", "bow-top");
    state.appendChild(el("div", "bow-state" + (status.warn ? " warn" : ""), status.text));
    // 다른 칸이 활 발사를 맡고 있으면 여기서 바로 넘겨받을 수 있게 한다.
    const assign = slot.nativeAttack.resolved ? null : sk2AssignButton(slot);
    if (assign) state.appendChild(assign);
    content.appendChild(state);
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

  // Index zero follows the current equipment. The remaining indices mirror Core::TotemKind + 1.
  const totemLabels = ["자동", "포격 쇠뇌", "공성 쇠뇌", "박격포", "충격파 토템", "선대 전사", "어둠의 우상", "주문 토템"];
  let totemButton = null;

  function renderTotemButton(data) {
    const value = data.totem?.selection;
    if (!Number.isInteger(value) || !totemLabels[value] || data.uiBuildMismatch) {
      totemButton?.remove();
      totemButton = null;
      if (sk2Mode === "totem") sk2Mode = "pick";
      return;
    }
    if (!totemButton) {
      totemButton = el("button", "sk2-more", "토템");
      totemButton.appendChild(el("span", "sk2-totem-suffix", " 설치"));
      totemButton.type = "button";
      totemButton.dataset.focus = "open:totem";
      totemButton.setAttribute("aria-controls", "sk2-side");
      sk2SpiritText.parentElement.appendChild(totemButton);
    }
    totemButton.title = `토템 설치 · ${totemLabels[value]}`;
    totemButton.setAttribute("aria-label", totemButton.title);
    totemButton.setAttribute("aria-pressed", String(sk2Mode === "totem"));
    totemButton.onclick = () => openSk2Mode(sk2Mode === "totem" ? "pick" : "totem", data);
  }

  function renderTotemList(data) {
    sk2BackHead("토템 설치", data);
    const scroll = el("div", "sk2-side-scroll sk2-totem-detail");
    const { selection, bond, range = 8, duration = 8, manual, embankments } = data.totem;
    let sentAt = null;
    const choices = el("div", "sk2-totem-choices");
    choices.setAttribute("role", "group");
    choices.setAttribute("aria-label", "다음에 설치할 토템");
    totemLabels.forEach((name, value) => {
      const row = el("button", "sk2-totem-row", name);
      row.type = "button";
      row.dataset.focus = `totem:${value}`;
      row.setAttribute("aria-pressed", String(value === selection));
      row.onclick = () => {
        if (!row.isConnected || activeTab !== "skills" || lastPanelData !== data ||
            sk2Mode !== "totem" || value === selection || (sentAt !== null && Date.now() - sentAt < 1000)) return;
        sentAt = Date.now();
        sendCommand({ op: "selectTotem", reqId: window.poeNextReqId(), selection: value, expected: selection });
      };
      choices.appendChild(row);
    });
    const attacks = ["쇠뇌를 들면 공성 쇠뇌, 그 외에는 포격 쇠뇌", "원거리 사격", "원거리 사격", "착탄 지점에 범위 피해",
      "발밑에 범위 피해", "가까운 적을 타격", "지속 피해", "손에 든 단발 공격 주문을 연결해야 합니다."];
    const auras = ["설치한 쇠뇌를 따름", "공격·시전 속도 증가", "이동 불가인 적에게 주는 피해 증폭", "추가 화염 피해",
      "효과 범위 증가", "영광 획득 증가", "지속 피해 증가", "치명타 확률 증가"];
    scroll.append(choices, el("div", "sk2-grant-summary", `다음 설치 · ${totemLabels[selection]}`));
    const hint = text => scroll.appendChild(el("p", "sk2-grant-description", text));
    hint(`마법 목록에서 ‘토템 설치’를 골라 ${Number(range.toFixed(2))}m 안의 빈 땅을 겨누세요.\n${Number(duration.toFixed(2))}초 유지 · 즐겨찾기 가능`);
    const extra = selection === 5 ? " + 인내 충전 3개" : selection === 7 ? " + 충전 3개 (권능부터 쓰고 인내로 보충)" : "";
    hint(bond ? "설치 마나·충전 면제 · 한 기당 정신력 75 예약. 사라지면 돌려줍니다. 공격에는 자체 마나를 씁니다."
      : `설치 비용 · 매지카 10${extra}`);
    if (manual) hint("직접 활이나 쇠뇌를 쏠 때만 준비된 토템이 한 발씩 따라 쏩니다.");
    hint(attacks[selection] + (embankments ? `\n오라 · ${auras[selection]} (같은 종류는 한 번만 적용)` : ""));
    sk2SideEl.appendChild(scroll);
  }

  function renderSk2Grants(data) {
    const grants = Array.isArray(data.grantedSkills) ? data.grantedSkills : [];
    const selected = sk2Mode === "grant" && grants.find((entry) => entry.id === sk2GrantId);
    if (!selected) {
      sk2GrantId = null;
      if (sk2Mode === "grant" || (sk2Mode === "grants" && !grants.length)) sk2Mode = "pick";
    }
    const scroll = sk2GrantList.scrollTop;
    sk2Grants.classList.toggle("hidden", !grants.length);
    sk2GrantCount.textContent = String(grants.length);
    sk2GrantList.textContent = "";
    sk2GrantList.append(...sk2GrantRows(data, grants, selected));
    sk2GrantList.scrollTop = scroll;
    // 낮은 창에서는 왼쪽 목록 대신 이 단추로 오른쪽에 목록을 연다.
    sk2GrantsOpen.classList.toggle("hidden", !grants.length);
    sk2GrantsOpen.textContent = `전직 스킬 ${grants.length}`;
    sk2GrantsOpen.setAttribute("aria-pressed", String(sk2Mode === "grants" || Boolean(selected)));
    sk2GrantsOpen.onclick = () => openSk2Mode("grants", data);
    return selected;
  }

  function sk2GrantRows(data, grants, selected) {
    return grants.map(skill => {
      const row = el("button", "sk2-grant-row");
      row.type = "button";
      row.dataset.focus = `grant:${skill.id}`;
      row.setAttribute("aria-controls", "sk2-side");
      row.setAttribute("aria-pressed", String(skill === selected));
      row.appendChild(el("span", "sk2-grant-name", grantText(skill.name)));
      row.appendChild(el("span", "sk2-grant-level", `Lv.${skill.level}`));
      const state = grantToggleSource(skill) ? ` · ${grantStatus(skill)}` : "";
      row.appendChild(el("span", "sk2-grant-type", grantActivation(skill) + state));
      if (!skill.ready) row.appendChild(el("span", "sk2-grant-reason", `준비 중 · ${grantReason(skill)}`));
      row.onclick = () => {
        sk2GrantId = skill.id;
        sk2Mode = "grant";
        renderSkills2(data);
      };
      return row;
    });
  }

  function renderSk2GrantList(data) {
    sk2BackHead("전직 스킬", data);
    const list = el("div", "sk2-side-scroll sk2-grant-list");
    list.append(...sk2GrantRows(data, data.grantedSkills));
    sk2SideEl.appendChild(list);
  }

  function renderSk2GrantDetail(data, skill) {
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
            sk2View = "sockets";
            sk2Mode = "pick";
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
      if ((model.next || links.length) && sk2Mode === "pick") {
        sk2Mode = "starter";
        starterPick = { option: choices[0] || links[0], link: !choices.length && links.length > 0 };
        starterFocus = true;
      }
    }
    if (!model || data.uiBuildMismatch || (!available && !starterPick?.link)) {
      if (sk2Mode === "starter") sk2Mode = "pick";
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
      sk2Mode = "pick";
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

  // 다시 그리면 단추가 모두 새로 생긴다. 같은 자리(data-focus)로 초점을 돌리고, 쓴 젬처럼 사라진 자리면 다음 후보나 고른 칸으로 보낸다.
  function restoreSk2Focus(key) {
    const nodes = Array.from(tabPanelSkills2.querySelectorAll("[data-focus]")).filter(n => !n.disabled && n.offsetHeight > 0);
    const target = nodes.find(n => n.dataset.focus === key) || (key.startsWith("pick:") && firstSk2Pick()) ||
      nodes.find(n => n.dataset.focus === `row:${sk2Selected}`);
    if (target) target.focus({ preventScroll: true });
  }

  // 스크롤한 채로 다시 그릴 때 보던 자리를 지킬 요소. key가 같을 때만 이어 간다.
  function keepSk2Scroll(root, key, selector, render) {
    const top = root.dataset.view === key ? root.querySelector(selector)?.scrollTop || 0 : 0;
    render();
    root.dataset.view = key;
    const node = top && root.querySelector(selector);
    if (node) node.scrollTop = top;
  }

  function renderSkills2(data) {
    const slots = data?.slots || [];
    if (!tabPanelSkills2 || !slots.length) return;
    const focused = tabPanelSkills2.contains(document.activeElement) ? document.activeElement : null;
    const focusKey = focused?.closest("[data-focus]")?.dataset.focus;
    const inCompare = Boolean(focused?.closest(".bow-compare"));
    if (sk2Mode === "starter" && focused?.classList.contains("start-gem")) starterFocus = true;
    starterState(data);
    if (!slots[sk2Selected]) {
      sk2Selected = (slots.find(s => s.nativeAttack?.resolved && !s.nativeAttack.weaponMismatch && s.nativeAttack.comparison) ||
        slots.find(s => s.occupied) || slots[0]).slotIndex;
    }
    const slot = slots[sk2Selected];
    if (pendingBow && !slots.some(s => s.nativeAttack?.comparison?.revision === pendingBow.revision)) pendingBow = null;
    if (!slot.occupied || ((sk2View === "compare" || sk2View === "record") && !slot.nativeAttack?.comparison)) sk2View = "sockets";
    if (sk2Mode !== "uncut") restoreUncutHome();
    sk2Hover = null;
    sk2Peek = "";
    renderSk2Spirit(data);
    renderTotemButton(data);
    const grant = renderSk2Grants(data);
    sk2Rows.textContent = "";
    for (const s of slots) sk2Rows.appendChild(sk2Row(s, data));
    keepSk2Scroll(sk2Board, `${sk2Selected}:${sk2View}`, ".sk2-detail, .bow-content", () => renderSk2Board(slot, data));
    keepSk2Scroll(sk2SideEl, `${sk2Mode}:${sk2GrantId}`, ".sk2-side-scroll", () => {
      sk2SideEl.textContent = "";
      sk2SideEl.className = `sk2-side mode-${sk2Mode}`;
      if (sk2Mode === "starter") renderStarter(data);
      else if (sk2Mode === "totem") renderTotemList(data);
      else if (grant) renderSk2GrantDetail(data, grant);
      else if (sk2Mode === "grants") renderSk2GrantList(data);
      else if (sk2Mode === "bag") renderSk2Bag(data);
      else if (sk2Mode === "uncut") renderSk2Uncut(data);
      else if (sk2Mode === "stats") renderSk2Stats(data);
      else renderSk2Pick(slot, data);
    });
    renderSk2Strip(data);
    fitSk2List();
    if (inCompare) sk2Board.querySelector(".bow-choices [aria-pressed=true]")?.focus({ preventScroll: true });
    else if (focusKey) restoreSk2Focus(focusKey);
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
      ["에너지 보호막", `${s.esCurrent} / ${s.esMax}`],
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
        lastCommandSlot?.slot === sk2Selected && sk2Board.querySelector(".bow-apply")?.offsetWidth) {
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
      const sent = lastCommandSlot;
      lastCommandSlot = null;
      const hadError = sk2SlotError !== null;
      sk2SlotError = !ok && sent ? { slot: sent.slot, message } : null;
      if (ok && sent) showSk2Notice(sent, message);
      if (hadError || sk2SlotError) renderSkills2(lastPanelData);
      // 고른 칸의 결과는 가운데 한 줄에 달라진 수치와 함께 보이므로 떠 있는 알림을 거둔다.
      const status = sk2Notice?.slot === sk2Selected && sk2Board.querySelector("[data-sk2-status]");
      if (status) {
        fillSk2Status(status, lastPanelData.slots[sk2Selected], lastPanelData);
        if (status.offsetWidth) panelToast.classList.add("hidden");
      }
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
      ? "SKSE Menu Framework 메뉴(처음 키 F1)의 Dragonborn in Exile에서 바꿉니다"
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
      sk2Sent = {};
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
        if (sk2Mode === "grant") sk2Mode = "pick";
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
        // The periodic update may have been queued before the gem was replaced.
        if (upd.gemId !== undefined && upd.gemId !== slot.gem.gemId) continue;
        if (upd.runtimeKey !== undefined && upd.runtimeKey !== slot.gem.runtimeKey) continue;
        if (skillsGen1 && upd.bow && slot.nativeAttack?.input === "bowRelease" &&
            (upd.bow.snipe === undefined || (upd.bow.snipe === true) === (slot.gem.gemId === "gem.Snipe")) &&
            (upd.bow.hail === undefined || (upd.bow.hail === true) === isHailGem(slot.gem)) &&
            Object.entries(upd.bow).some(([key, value]) => slot.nativeAttack[key] !== value)) {
          Object.assign(slot.nativeAttack, upd.bow);
        }
        if (upd.skillState) slot.skillState = upd.skillState;
        if (upd.meta && slot.meta) slot.meta = upd.meta;
        if (upd.buff && slot.buff) slot.buff = upd.buff;
        if (upd.glory && slot.computed?.gloryCost > 0) Object.assign(slot.computed, upd.glory);
        // 세대 0은 칸 카드, 세대 1은 가운데의 자세한 상태를 제자리에서 채운다.
        const root = skillsGen1 ? sk2Board : slotsList;
        const node = root.querySelector(`[data-runtime-slot="${upd.slotIndex}"]`);
        if (node) fillSlotRuntime(node, slot);
        (slot.gem.socketedGems || []).forEach((child, idx) => {
          if (child.kind !== "nativeSpell") return;
          const childNode = root.querySelector(`[data-runtime-child="${upd.slotIndex}:${idx}"]`);
          if (childNode) fillMetaChildStatus(childNode, slot, child, idx);
        });
        if (skillsGen1) refreshSk2Runtime(slot, lastPanelData);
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
    sk2Mode = "pick";
    sk2View = "sockets";
    sk2List = { slot: null, kind: null, source: null, page: 0 };
    clearSk2Notice();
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
    if (activeTab === "skills" && skillsGen1 && lastPanelData) {
      const closeBtn = sk2Mode !== "pick" && sk2SideEl.querySelector(".sk2-close");
      if (closeBtn) {
        closeBtn.click();
        return true;
      }
      if (sk2View !== "sockets") {
        setSk2View("sockets", lastPanelData);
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
