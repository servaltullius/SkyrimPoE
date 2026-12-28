// 1.0 전직 시험 패키지에서만 index.html의 맨 끝에 넣는다. 명시적인 호스트 호출 전에는 조작하지 않는다.
(() => {
  "use strict";

  const meta = window.POE_TREE?.meta;
  if (meta?.schema !== "skyrimpoe.treePreview" || meta.gameVersion !== "1.0-preview" ||
      typeof meta.buildId !== "string" || !meta.buildId || window.poeTestChoices) return;

  const stages = new Set();
  const replies = new Map();
  let panel = null;
  let revision = 0;
  let beforeRevision = 0;
  let running = false;
  let deadline = 0;
  let step = "";

  const update = window.poeUpdatePanel;
  window.poeUpdatePanel = (json) => {
    update(json);
    panel = JSON.parse(json);
    revision++;
  };
  const close = window.poeOnPanelClose;
  window.poeOnPanelClose = () => {
    panel = null;
    close();
  };
  const toast = window.poeToast;
  window.poeToast = (json) => {
    toast(json);
    if (!running) return;
    const reply = JSON.parse(json);
    if (reply.op && reply.reqId) replies.set(reply.op + "/" + reply.reqId, reply);
  };

  function check(value, message) {
    if (!value) throw new Error(message);
  }
  function element(id) {
    const node = document.getElementById(id);
    check(node && !node.disabled && node.getClientRects().length, "열리지 않은 요소 " + id);
    return node;
  }
  async function waitFor(predicate, reason) {
    const limit = Math.min(deadline, performance.now() + 5500);
    while (!predicate()) {
      check(performance.now() < limit, reason);
      await new Promise(resolve => setTimeout(resolve, 30));
    }
  }
  const tree = () => panel.tree;
  const has = id => tree().allocatedNodes.includes(id);
  const chosen = (id, effect) => has(id) && tree().choiceSelections[id] === effect;
  const empty = () => !tree().allocatedNodes.length && !Object.keys(tree().choiceSelections).length;

  // DOM 핸들러가 보낸 요청을 동기적으로 관찰한다. 전달·요청 번호·빌드 확인은 원래 브리지에 맡긴다.
  function capture(action) {
    check(performance.now() < deadline, "단계 제한 시간 초과");
    check(panel?.tree?.loaded && panel.freePassiveRefund && !panel.uiBuildMismatch, "시험 상태가 바뀜");
    element("panel-backdrop");
    const send = window.poeSendCommand;
    const sent = [];
    window.poeSendCommand = cmd => { sent.push(cmd); send(cmd); };
    try {
      action();
    } finally {
      window.poeSendCommand = send;
    }
    return sent;
  }
  async function change(op, action, applied, expectOk = true) {
    const prior = revision;
    replies.clear();
    const sent = capture(action);
    check(sent.length === 1 && sent[0].op === op && sent[0].reqId > 0, op + " 요청 불일치");
    const key = op + "/" + sent[0].reqId;
    await waitFor(() => replies.has(key), key + " 응답 누락");
    const reply = replies.get(key);
    check(reply.ok === expectOk, key + " 예상 밖 결과 " + reply.message);
    await waitFor(() => revision > prior && panel?.tree && applied(), key + " 패널 결과 불일치");
  }
  async function tab(name) {
    const prior = revision;
    const sent = capture(() => element("tab-btn-" + name).click());
    check(sent.length === 1 && sent[0].op === "switchTab" && sent[0].tab === name, "탭 요청 불일치");
    await waitFor(() => revision > prior && panel?.activeTab === name, name + " 탭 상태 누락");
    element(name === "skills" ? "tab-panel-skills2" : "tab-panel-tree");
  }
  async function selectClass(name, asc) {
    step = "직업 " + name;
    if (tree().classSelected) element("btn-tree-change-class").click();
    const card = [...element("tree-class-grid").querySelectorAll(".class-card")].find(button =>
      button.querySelector(".class-card-title").textContent.endsWith("(" + name + ")"));
    check(card, "직업 카드 없음");
    await change("treeSelectClass", () => card.click(), () =>
      tree().generation === 1 && tree().classSelected && tree().classContentId === "cls." + name && empty());
    await selectAscendancy(asc);
  }
  async function selectAscendancy(asc) {
    step = "전직 " + asc;
    await change("treeSelectAscendancy", () => {
      const select = element("tree-asc-select");
      const option = [...select.options].find(entry => entry.value === asc);
      check(option, "전직 항목 없음");
      // 준비 중인 전직은 패널에서 고를 수 없다(결정 553). 예전 저장처럼 이미 고른 상태를 명령으로 만든다.
      if (option.disabled) {
        window.poeSendCommand({ op: "treeSelectAscendancy", reqId: window.poeNextReqId(), ascendancyId: asc });
        return;
      }
      select.value = asc;
      select.dispatchEvent(new Event("change", { bubbles: true }));
    }, () => tree().ascendancyId === asc);
  }
  function locate(id, hidden = false) {
    const input = element("tree-search-input");
    input.value = "#" + id;
    input.dispatchEvent(new Event("input", { bubbles: true }));
    if (!hidden) element("btn-tree-search-next").click();
    check(element("tree-search-count").textContent === (hidden ? "0건" : "1/1"), "검색 불일치 #" + id);
  }
  function clickNode(id, right = false) {
    locate(id);
    const canvas = element("tree-canvas");
    const box = canvas.getBoundingClientRect();
    const mouse = (type, button) => canvas.dispatchEvent(new MouseEvent(type, {
      clientX: box.left + box.width / 2, clientY: box.top + box.height / 2,
      button, bubbles: true, cancelable: true,
    }));
    mouse("mousemove", 0);
    if (right) mouse("contextmenu", 2);
    else {
      mouse("mousedown", 0);
      mouse("mouseup", 0);
    }
  }
  function choose(id, effect, cancel = false) {
    clickNode(id);
    const option = element("tree-attribute-list").querySelector(
      'input[name="tree-effect-' + id + '"][value="' + effect + '"]');
    check(option && !option.checked, "선택지 누락 또는 자동 선택 #" + effect);
    option.click();
    element(cancel ? "btn-attribute-close" : "btn-attribute-apply").click();
  }
  async function clearAscendancy() {
    step = "전직 전체 회수";
    await change("treeRefundAll", () => element("btn-tree-refund-asc").click(),
      () => empty() && !tree().ascendancyId && tree().availableAscendancyPoints === 8);
  }
  async function refund(id) {
    step = "회수 #" + id;
    await change("treeRefundNode", () => clickNode(id, true),
      () => !has(id) && tree().choiceSelections[id] === undefined);
  }
  async function triggeredSkill(expected, blade = false) {
    const [id, name, effect] = blade ? ["WeaponmasterTriggeredBladePillarPlayer", "검은 근위대의 칼날", 19496]
      : ["SandDiskPlayer", "사구의 모래", 52303];
    step = expected ? name + " 상세" : "회수 후 전직 스킬";
    await tab("skills");
    const skill = panel.grantedSkills?.find(item => item.id === id);
    const row = [...document.querySelectorAll(".sk2-grant-row")].find(button =>
      button.querySelector(".sk2-grant-name").textContent === name);
    if (expected) {
      check(skill?.ready && skill.enabled && skill.level === 20 && skill.activation === "builtIn" &&
        skill.sources.some(src => src.nodeId === 30726 && src.effectId === effect), "부여 스킬 자료 불일치");
      if (blade) check(skill.storedUses === 5 && skill.cooldownMs === 500, "칼날 사용 횟수 또는 회복 시간");
      check(row && row.getClientRects().length && row.querySelector(".sk2-grant-type").textContent === "자동",
        "자동 스킬 행 없음");
      check(capture(() => row.click()).length === 0, "상세 열기가 명령을 보냄");
      const detail = element("sk2-side").querySelector(".sk2-grant-detail");
      check(detail?.dataset.skillId === skill.id && detail.innerText.includes("Lv.20") &&
        detail.innerText.includes("#" + effect) && !detail.querySelector(".sk2-grant-reason,button"),
        "스킬 상세 불일치");
    } else {
      check(!skill && !row && !document.querySelector(".sk2-grant-detail"), "회수한 스킬이 남음");
    }
    await tab("tree");
  }
  const blood = () => panel.grantedSkills?.find(item => item.id === "WeaponmasterBloodLossReservationPlayer");
  async function bloodSkill(expected, activate) {
    step = "투기장의 피 " + (activate ? "켜기" : "재로드");
    await tab("skills");
    const skill = blood();
    check(skill?.ready && skill.level === 20 && skill.enabled === expected && skill.reservation === 0 &&
      skill.activation === "persistent" && skill.sources.some(src => src.nodeId === 30726 && src.effectId === 49529),
      "지속 스킬 상태 불일치");
    const row = [...document.querySelectorAll(".sk2-grant-row")].find(button =>
      button.querySelector(".sk2-grant-name").textContent === "투기장의 피");
    check(row && capture(() => row.click()).length === 0, "투기장의 피 행 없음");
    const toggle = () => element("sk2-side").querySelector(".sk2-grant-toggle");
    check(toggle()?.textContent === (expected ? "끄기" : "켜기"), "지속 스킬 버튼 불일치");
    if (activate) {
      await change("treeToggleGrantedSkill", () => toggle().click(), () => blood()?.enabled === true);
      check(toggle()?.textContent === "끄기", "켠 뒤 버튼 불일치");
    }
    await tab("tree");
  }
  async function before() {
    check(!tree().classSelected && empty(), "최초 상태가 아님");
    await selectClass("Duelist", "asc.MasteratArms");
    step = "군벌 취소";
    locate(19007);
    check(!capture(() => choose(635, 19007, true)).length && empty(), "취소 시 상태가 바뀜");
    step = "적검단 선택";
    await change("treeAllocatePath", () => choose(635, 19007),
      () => chosen(635, 19007) && tree().spentAscendancyPoints === 2);
    step = "다른 군벌 거절";
    locate(40578, true);
    await change("treeAllocatePath", () => window.poeSendCommand({
      op: "treeAllocatePath", nodes: [40578], reqId: window.poeNextReqId(),
    }), () => chosen(635, 19007) && !has(40578) && tree().spentAscendancyPoints === 2, false);
    step = "군벌 의존 노드";
    await change("treeAllocatePath", () => clickNode(52449), () => has(52449));
    check(tree().refundNodeCosts[635]?.blockedBy?.includes(52449) &&
      capture(() => clickNode(635, true)).length === 0 && element("panel-toast").textContent.includes("#52449"),
      "의존 회수 차단 누락");
    await refund(52449);
    await refund(635);
    await clearAscendancy();
    await selectAscendancy("asc.MasteratArms");
    step = "투기장의 피 선택";
    await change("treeAllocatePath", () => choose(30726, 49529), () => chosen(30726, 49529));
    await bloodSkill(false, true);
    return "군벌 취소·선택·분기 거절·의존 회수 및 투기장의 피 Lv.20 활성화";
  }
  async function sand() {
    check(chosen(30726, 49529) && tree().ascendancyId === "asc.MasteratArms" &&
      tree().classContentId === "cls.Duelist", "재로드한 선택 불일치");
    await bloodSkill(true, false);
    await refund(30726);
    check(!blood(), "회수한 지속 스킬이 남음");
    step = "사구의 모래 선택";
    await change("treeAllocatePath", () => choose(30726, 52303), () => chosen(30726, 52303));
    await triggeredSkill(true);
    return "켜 둔 지속 스킬 재로드·회수 및 사구의 모래 자동 Lv.20 확인";
  }
  async function blades() {
    check(chosen(30726, 52303) && tree().ascendancyId === "asc.MasteratArms" &&
      tree().classContentId === "cls.Duelist", "재로드한 선택 불일치");
    await triggeredSkill(true);
    await refund(30726);
    await triggeredSkill(false);
    step = "검은 근위대의 칼날 선택";
    await change("treeAllocatePath", () => choose(30726, 19496), () => chosen(30726, 19496));
    await triggeredSkill(true, true);
    return "원반 회수 및 검은 근위대의 칼날 자동 Lv.20 확인";
  }
  async function restraint() {
    check(chosen(30726, 19496), "칼날 선택 불일치");
    step = "방어 방식 · 절제";
    await change("treeAllocatePath", () => choose(57008, 60964), () => chosen(57008, 60964) && has(1276));
    check(chosen(30726, 19496) && tree().spentAscendancyPoints === 4, "선행 선택 또는 포인트 불일치");
    return "성장기를 유지한 채 방어 방식 절제 선택";
  }
  async function abundance() {
    check(chosen(57008, 60964), "절제 선택 불일치");
    await refund(57008);
    step = "방어 방식 · 풍요";
    await change("treeAllocatePath", () => choose(57008, 14514), () => chosen(57008, 14514));
    return "절제 회수 후 풍요 선택";
  }
  async function feint() {
    check(chosen(57008, 14514), "풍요 선택 불일치");
    await refund(57008);
    step = "방어 방식 · 유인과 반격";
    await change("treeAllocatePath", () => choose(57008, 25284), () => chosen(57008, 25284));
    return "풍요 회수 후 유인과 반격 선택";
  }
  async function pathfinder() {
    check(chosen(30726, 19496) && chosen(57008, 25284), "성장기 또는 방어 방식 선택 불일치");
    await clearAscendancy();
    await triggeredSkill(false, true);
    await selectClass("Ranger", "asc.Pathfinder");
    const base = tree().availableNormalPoints;
    step = "소서리스의 길";
    await change("treeAllocatePath", () => choose(16433, 12795), () =>
      chosen(16433, 12795) && tree().grantedPassivePoints === 5 && tree().availableNormalPoints === base + 5);
    step = "소서리스 시작점";
    await change("treeAllocatePath", () => clickNode(4739), () => has(4739) && tree().availableNormalPoints === base + 4);
    step = "추가 시작점 의존 회수 차단";
    check(tree().refundNodeCosts[16433]?.blockedBy?.includes(4739) &&
      capture(() => clickNode(16433, true)).length === 0 && element("panel-toast").textContent.includes("#4739"),
      "추가 시작점의 의존 노드 안내 누락");
    // Verify the same refusal below the UI, even in this free-refund fixture.
    await change("treeRefundNode", () => window.poeSendCommand({
      op: "treeRefundNode", nodeId: 16433, expectedRegretCost: 0, reqId: window.poeNextReqId(),
    }), () => has(4739) && chosen(16433, 12795) && tree().availableNormalPoints === base + 4, false);
    await refund(4739);
    await refund(16433);
    check(tree().availableNormalPoints === base + 1, "선택 4점 회수 불일치");
    await clearAscendancy();
    check(tree().availableNormalPoints === base, "전직 회수 후 잔액 불일치");
    return "재로드·스킬 제거와 길의 탐색자 +5점·추가 시작점·회수 확인";
  }

  async function forgeSkill(effect, name, id) {
    step = "캐디건의 대장간 · " + name;
    await change("treeAllocatePath", () => choose(15622, effect), () => chosen(15622, effect));
    await tab("skills");
    const grant = () => panel.grantedSkills?.find(item => item.id === id);
    const skill = grant();
    check(panel.grantedSkills.length === 1 && skill?.level === 20 && skill.ready && !skill.enabled &&
      skill.reservation === 0 && skill.activation === "persistent" &&
      skill.sources.some(src => src.nodeId === 15622 && src.effectId === effect), "룬 스킬 출처 또는 점유 불일치");
    const row = [...document.querySelectorAll(".sk2-grant-row")].find(button =>
      button.querySelector(".sk2-grant-name").textContent === name);
    check(row && capture(() => row.click()).length === 0, "룬 스킬 행 없음");
    const toggle = () => element("sk2-side").querySelector(".sk2-grant-toggle");
    check(toggle()?.textContent === "켜기", "룬 스킬 버튼 없음");
    for (const enabled of [true, false, true]) {
      await change("treeToggleGrantedSkill", () => toggle().click(), () => grant()?.enabled === enabled);
      check(toggle()?.textContent === (enabled ? "끄기" : "켜기"), "룬 스킬 활성 상태 불일치");
    }
    await tab("tree");
    return name + " Lv.20 · 점유 0, 켜기·끄기·다시 켜기";
  }
  async function leylines() {
    await selectClass("Shadow", "asc.Infiltrator");
    return forgeSkill(53147, "지맥", "AscendancyLeylinesPlayer");
  }
  async function remnants() {
    check(chosen(15622, 53147), "지맥 선택 불일치");
    await refund(15622);
    check(!panel.grantedSkills.length, "회수한 지맥이 남음");
    return forgeSkill(51605, "칼구르의 잔류물", "AscendancyMetaRemnantsOfKalguurPlayer");
  }
  async function withdrawWard() {
    check(chosen(15622, 51605), "잔류물 선택 불일치");
    await clearAscendancy();
    await tab("skills");
    check(!panel.grantedSkills.length && !document.querySelector(".sk2-grant-row, .sk2-grant-detail"),
      "회수한 룬 스킬이 남음");
    await tab("tree");
    return "전직 전체 회수 후 스킬·효과 제거 확인";
  }

  const breachSkill = () => panel.grantedSkills?.find(item => item.id === "IntoTheBreachPlayer");
  async function breach() {
    await selectClass("Monk", "asc.AcolyteofChayula");
    step = "백일몽";
    await change("treeAllocatePath", () => clickNode(50098), () => has(50098) && !!breachSkill());
    check(!tree().choiceSelections[50098] && !breachSkill().enabled && breachSkill().level === 20,
      "선택 없는 백일몽의 초기 상태");
    await tab("skills");
    const row = [...document.querySelectorAll(".sk2-grant-row")].find(button =>
      button.querySelector(".sk2-grant-name").textContent === "균열 속으로");
    check(row && capture(() => row.click()).length === 0, "균열 속으로 행 없음");
    await change("treeToggleGrantedSkill", () => element("sk2-side").querySelector(".sk2-grant-toggle").click(),
      () => breachSkill()?.enabled);
    await tab("tree");
    for (const id of [56331, 26283, 664]) {
      step = "자각몽 " + id;
      await change("treeAllocatePath", () => choose(52395, id), () => chosen(52395, id) && breachSkill()?.enabled);
      if (id !== 664) {
        await refund(52395);
        check(breachSkill()?.enabled, "자각몽만 회수했는데 균열이 사라짐");
      }
    }
    return "균열 속으로 Lv.20 켜기와 생명력·마나·힘의 선택";
  }
  async function after() {
    check(chosen(52395, 664) && breachSkill()?.enabled, "자각몽 상태 불일치");
    await change("treeRefundNode", () => clickNode(50098, true),
      () => chosen(52395, 664) && has(50098) && breachSkill()?.enabled, false);
    await clearAscendancy();
    check(!panel.grantedSkills.length, "균열 속으로 회수 불일치");
    return "의존 회수 거절, 전체 회수 후 균열과 화염 제거";
  }

  async function allocateNormals(ids) {
    const points = tree().availableNormalPoints;
    for (const id of ids) {
      step = "일반 패시브 경로 #" + id;
      await change("treeAllocatePath", () => {
        clickNode(id);
        const modal = document.getElementById("tree-attribute-modal");
        if (modal.classList.contains("hidden")) return;
        const choices = [...element("tree-attribute-list").querySelectorAll("fieldset")];
        check(choices.length && choices.every(row => !row.classList.contains("tree-effect-options")),
          "능력치 경로에 예상 밖 선택");
        for (const group of choices) {
          const option = group.querySelector('input[name^="tree-attribute-"][value="57022"]');
          check(option && !option.checked, "지능 선택 누락 또는 자동 선택");
          option.click();
        }
        element("btn-attribute-apply").click();
      }, () => has(id));
    }
    check(tree().allocatedNodes.length === points - tree().availableNormalPoints, "일반 경로 잔액 불일치");
  }
  async function keystones() {
    check(empty() && tree().classContentId === "cls.Monk", "키스톤 시험 시작 상태 불일치");
    await allocateNormals([517, 16498, 55048, 59451]);
    return "기절·상태 이상 한계치, 불굴의 의지, 고통의 조율, 위축되는 분해";
  }
  async function implants() {
    step = "키스톤 회수";
    check([517, 16498, 55048, 59451].every(has), "키스톤 누락");
    await change("treeRefundAll", () => element("btn-tree-refund-all").click(), () =>
      empty() && !Object.keys(tree().attributeSelections).length);
    await selectClass("Mercenary", "asc.GemlingLegionnaire");
    for (const id of [32952, 63259, 37397]) {
      step = "마석 이식 #" + id;
      await change("treeAllocatePath", () => choose(60287, id), () => chosen(60287, id));
      if (id !== 37397) await refund(60287);
    }
    return "키스톤 전체 회수, 힘·민첩·지능 마석 이식";
  }
  async function withdrawImplants() {
    check(chosen(60287, 37397), "신경학적 이식물 누락");
    await clearAscendancy();
    return "마석 이식 회수와 계산 레벨 복구";
  }

  const routeChecks = [
    // id, inactive lines, whole node deferred
    [40904, 3, true], [24387, 1, false], [25619, 0, false], [3608, 2, true], [44299, 0, false],
  ];
  async function mixed() {
    check(empty() && tree().classContentId === "cls.Mercenary" && !tree().ascendancyId, "혼합 노드 시작 상태");
    await allocateNormals(routeChecks.map(row => row[0]));
    for (const [id, inactive, deferred] of routeChecks) {
      step = "혼합 노드 표시 #" + id;
      locate(id);
      const canvas = element("tree-canvas"), box = canvas.getBoundingClientRect();
      canvas.dispatchEvent(new MouseEvent("mousemove", {
        clientX: box.left + box.width / 2, clientY: box.top + box.height / 2, bubbles: true,
      }));
      const tooltip = element("tree-tooltip");
      const source = window.poeTreeModule.rules.nodeById.get(id);
      check(tooltip.querySelector(".tt-title")?.textContent === source.nameKo &&
        Boolean(tooltip.querySelector(".tt-deferred")) === deferred &&
        tooltip.querySelectorAll(".tt-stat-inactive").length === inactive, "효과 또는 보류 표시 불일치");
    }
    return "혼합 노드 5개와 미지원 대가 표시";
  }

  async function withdrawMixed() {
    check(routeChecks.every(([id]) => has(id)), "혼합 노드 누락");
    const expected = tree().availableNormalPoints + tree().allocatedNodes.length;
    await change("treeRefundAll", () => element("btn-tree-refund-all").click(), () =>
      empty() && !Object.keys(tree().attributeSelections).length && tree().availableNormalPoints === expected);
    return "일반 포인트 전액과 혼합 노드 효과 회수";
  }

  // Complete the live dialog exactly once per path. Some parents have another choice on the way.
  function choosePath(id, effectId) {
    clickNode(id);
    const groups = element("tree-attribute-list").querySelectorAll("fieldset");
    check(groups.length && !document.querySelector("#tree-attribute-list input:checked"), "자동 선택 감지");
    let found = false;
    for (const group of groups) {
      const target = group.querySelector('input[name="tree-effect-' + id + '"][value="' + effectId + '"]');
      const option = target || group.querySelector('input[name^="tree-effect-"]');
      check(option && !option.disabled, "경로 선택 누락");
      if (target) {
        found = true;
        const effect = window.poeTreeModule.rules.nodeById.get(id).choiceEffects.find(e => e.effectId === effectId);
        const label = target.closest("label");
        check(label && Boolean(label.querySelector(".tt-deferred")) === effect.deferred &&
          (!effect.deferred || (effect.deferredReason && label.textContent.includes(effect.deferredReason))),
        "선택 전 보류 사유 누락 #" + effectId);
      }
      option.click();
    }
    check(found, "대상 선택 누락");
    element("btn-attribute-apply").click();
  }

  function verifyGrants() {
    const rules = window.poeTreeModule.rules;
    const expected = new Map();
    for (const nodeId of tree().allocatedNodes) {
      const node = rules.nodeById.get(nodeId);
      const effect = node.grantSkill ? { ...node, effectId: nodeId } : rules.selectedEffect(node, tree());
      if (!effect?.grantSkill) continue;
      const key = nodeId + "/" + effect.effectId;
      expected.set(key, { grant: effect.grantSkill, ready: !effect.deferred, reason: effect.deferredReason });
    }
    const skills = panel.grantedSkills;
    check(Array.isArray(skills) && skills.length === new Set([...expected.values()].map(e => e.grant.id)).size,
      "부여 목록 중복 또는 누락");
    for (const skill of skills) {
      check(skill.level === 20 && skill.sources.length && skill.ready === !skill.reason &&
        skill.enabled === (skill.ready && skill.activation === "builtIn"), "부여 레벨·활성 또는 보류 누락");
      for (const { nodeId, effectId } of skill.sources) {
        const key = nodeId + "/" + effectId;
        const entry = expected.get(key);
        check(entry && skill.id === entry.grant.id && skill.name === entry.grant.nameKo &&
          skill.activation === entry.grant.activation && skill.ready === entry.ready, "부여 출처 불일치 " + key);
        check(!entry.reason || skill.reason.includes(entry.reason), "부여 보류 사유 불일치 " + key);
        expected.delete(key);
      }
    }
    check(!expected.size, "부여 출처 누락");
  }

  async function sweep(batch) {
    const rules = window.poeTreeModule.rules;
    const parents = window.POE_TREE.nodes.filter(n => n.choiceEffects?.length).sort((a, b) => a.id - b.id);
    check(parents.length === 15 && empty() && !tree().ascendancyId && !panel.grantedSkills.length, "전수 시험 전제");
    const base = tree().availableNormalPoints;
    let count = 0, grants = 0, deferred = 0;
    for (const parent of parents.slice(batch * 5, batch * 5 + 5)) {
      const cls = rules.classById.get(rules.ascById.get(parent.asc).classId);
      if (tree().classContentId !== cls.contentId) await selectClass(cls.name, parent.asc);
      else await selectAscendancy(parent.asc);
      for (const option of parent.choiceEffects) {
        const id = parent.id, effect = option.effectId;
        step = "전수 선택 #" + id + "/" + effect;
        await change("treeAllocatePath", () => choosePath(id, effect), () => chosen(id, effect));
        check(has(id) && tree().spentAscendancyPoints === tree().allocatedNodes.length &&
          tree().availableAscendancyPoints + tree().spentAscendancyPoints === 8, "전직 잔액 오류");
        const selected = rules.selectedEffect(parent, tree());
        check(selected?.effectId === effect && rules.resolveNode(parent, tree()).effectId === effect, "효과 불일치");
        verifyGrants();
        count++;
        if (selected.grantSkill) grants++;
        if (selected.deferred) deferred++;
        await refund(id);
        verifyGrants();
      }
      await clearAscendancy();
      check(tree().availableNormalPoints === base && !panel.grantedSkills.length, "전수 회수 후 잔여 효과");
    }
    return "부모 5개, 선택 " + count + "개, 부여 " + grants + "개, 보류 " + deferred + "개 할당·회수";
  }
  const sweepA = () => sweep(0);
  const sweepB = () => sweep(1);
  const sweepC = () => sweep(2);

  window.poeTestChoices = async stage => {
    if (!["before", "sand", "blades", "restraint", "abundance", "feint", "pathfinder", "leylines", "remnants",
          "withdrawWard", "breach", "after", "keystones", "implants", "withdrawImplants",
          "mixed", "withdrawMixed", "sweepA", "sweepB", "sweepC"].includes(stage) ||
      running || stages.has(stage)) return;
    stages.add(stage);
    running = true;
    deadline = performance.now() + 40000;
    step = "시험 초기 상태";
    let ok = false;
    let detail;
    try {
      await waitFor(() => panel?.activeTab === "tree" && tree()?.loaded && revision > beforeRevision &&
        panel.exileLevel === 90 && panel.freePassiveRefund === true && !panel.uiBuildMismatch &&
        (!tree().classSelected || tree().generation === 1) && tree().ascendancyMilestonesBitmask === 15 &&
        document.querySelector("#tree-canvas")?.getClientRects().length, "새 트리 패널 또는 시험 전제 누락");
      detail = await ({ before, sand, blades, restraint, abundance, feint, pathfinder, leylines, remnants,
        withdrawWard, breach, after, keystones, implants, withdrawImplants,
        mixed, withdrawMixed, sweepA, sweepB, sweepC })[stage]();
      ok = true;
    } catch (error) {
      detail = (step + " · " + error.message).slice(0, 200);
    } finally {
      beforeRevision = revision;
      replies.clear();
      running = false;
    }
    window.poeSendCommand({ op: "choiceTrialResult", stage, ok, detail });
  };
})();
