(() => {
  "use strict";

  const equippedList = document.getElementById("gear-equipped-list");
  const charmsUnlockedEl = document.getElementById("gear-charms-unlocked");
  const charmsListEl = document.getElementById("gear-charms-list");
  const bagList = document.getElementById("gear-bag-list");
  const bagCountEl = document.getElementById("gear-bag-count");
  const selectedTagEl = document.getElementById("gear-selected-tag");
  const itemCardEl = document.getElementById("gear-item-card");
  const wisdomCountEl = document.getElementById("gear-wisdom-count");
  const tokenListEl = document.getElementById("gear-token-list");
  const jewellerCountEl = document.getElementById("gear-jeweller-count");
  const jewellerListEl = document.getElementById("gear-jeweller-list");
  const currencyGridEl = document.getElementById("gear-currency-grid");
  const gearStatsGrid = document.getElementById("gear-stats-grid");

  if (!equippedList || !bagList || !itemCardEl) {
    window.poeGearModule = {
      setActive() {},
      updateState() {},
      onPanelClose() {},
    };
    return;
  }

  // 화폐 종류 인덱스(Core::CurrencyKind와 1:1 일치)
  const KIND_WISDOM = 0;
  const KIND_REGRET = 10;
  const KIND_JEWELLER = 11;

  let isActive = false;
  let lastData = null;
  let selectedRef = null; // { source: "equipped"|"bag", slotIndex, baseFormId, uniqueId, equipped }
  let pendingStampBaseFormId = 0; // 검수 Major #5: 미추적(uniqueId===0) 스택 제작 직후 새로 스탬핑된 UID 우선 추적
  let prevTrackedBagKeySet = new Set();

  function el(tag, className, text) {
    const node = document.createElement(tag);
    if (className) node.className = className;
    if (text !== undefined && text !== null) node.textContent = String(text);
    return node;
  }

  function rarityBadgeInfo(rarity) {
    if (rarity === "unique") return { text: "[고유]", badgeCls: "badge-rarity-unique", textCls: "rarity-unique" };
    if (rarity === "rare") return { text: "[희귀]", badgeCls: "badge-rarity-rare", textCls: "rarity-rare" };
    if (rarity === "magic") return { text: "[매직]", badgeCls: "badge-rarity-magic", textCls: "rarity-magic" };
    return { text: "[일반]", badgeCls: "badge-rarity-normal", textCls: "rarity-normal" };
  }

  function bagTrackKey(item) {
    return `${item.baseFormId}:${item.uniqueId}`;
  }

  function resolveSelection(gear) {
    const eq = (gear && gear.equippedSlots) || [];
    const bag = (gear && gear.bagItems) || [];

    if (selectedRef) {
      if (selectedRef.source === "equipped") {
        const slot = eq[selectedRef.slotIndex];
        if (slot && slot.occupied) {
          selectedRef = {
            source: "equipped",
            slotIndex: slot.slotIndex,
            baseFormId: slot.baseFormId,
            uniqueId: slot.uniqueId,
          };
          return { item: slot, preferEquipped: true };
        }
      } else if (selectedRef.source === "bag") {
        // 검수 Major #5: 미추적(uniqueId===0) 스택(×2 이상)에 오브를 바른 직후에는 새로 생성된 추적 UID를 최우선 선택한다.
        if (selectedRef.uniqueId === 0 && pendingStampBaseFormId === selectedRef.baseFormId) {
          const newlyStamped = bag.find(
            (b) =>
              b.baseFormId === selectedRef.baseFormId &&
              b.uniqueId > 0 &&
              !prevTrackedBagKeySet.has(bagTrackKey(b))
          );
          pendingStampBaseFormId = 0;
          if (newlyStamped) {
            selectedRef = {
              source: "bag",
              slotIndex: newlyStamped.slotIndex,
              baseFormId: newlyStamped.baseFormId,
              uniqueId: newlyStamped.uniqueId,
              equipped: Boolean(newlyStamped.equipped),
            };
            return { item: newlyStamped, preferEquipped: Boolean(newlyStamped.equipped) };
          }
        }
        // 1) 정확한 (baseFormId, uniqueId, equipped) 일치 우선
        const exact = bag.find(
          (b) =>
            b.baseFormId === selectedRef.baseFormId &&
            b.uniqueId === selectedRef.uniqueId &&
            Boolean(b.equipped) === Boolean(selectedRef.equipped)
        );
        if (exact) {
          return { item: exact, preferEquipped: Boolean(exact.equipped) };
        }
        // 2) 미추적 일반(uniqueId===0) 아이템이 사라지고 새 uniqueId가 부여된 경우 폴백 추적
        if (selectedRef.uniqueId === 0) {
          const newlyStamped = bag.find(
            (b) =>
              b.baseFormId === selectedRef.baseFormId &&
              b.uniqueId > 0 &&
              !prevTrackedBagKeySet.has(bagTrackKey(b))
          );
          if (newlyStamped) {
            selectedRef = {
              source: "bag",
              slotIndex: newlyStamped.slotIndex,
              baseFormId: newlyStamped.baseFormId,
              uniqueId: newlyStamped.uniqueId,
              equipped: Boolean(newlyStamped.equipped),
            };
            return { item: newlyStamped, preferEquipped: Boolean(newlyStamped.equipped) };
          }
        }
      }
    }

    // 기본 선택: 첫 번째 착용 장비 -> 첫 번째 가방 장비
    const firstEq = eq.find((s) => s.occupied);
    if (firstEq) {
      selectedRef = {
        source: "equipped",
        slotIndex: firstEq.slotIndex,
        baseFormId: firstEq.baseFormId,
        uniqueId: firstEq.uniqueId,
        equipped: true,
      };
      return { item: firstEq, preferEquipped: true };
    }
    if (bag.length > 0) {
      const b0 = bag[0];
      selectedRef = {
        source: "bag",
        slotIndex: b0.slotIndex,
        baseFormId: b0.baseFormId,
        uniqueId: b0.uniqueId,
        equipped: Boolean(b0.equipped),
      };
      return { item: b0, preferEquipped: Boolean(b0.equipped) };
    }

    selectedRef = null;
    return null;
  }

  function renderEquippedList(gear) {
    equippedList.textContent = "";
    const slots = (gear && gear.equippedSlots) || [];
    for (const slot of slots) {
      if (!slot.occupied) {
        const row = el("div", "gear-row empty");
        row.appendChild(el("span", "gear-slot-tag", slot.slotLabel));
        row.appendChild(el("span", "section-sub", "(비어 있음)"));
        equippedList.appendChild(row);
        continue;
      }

      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "gear-row";
      if (selectedRef && selectedRef.source === "equipped" && selectedRef.slotIndex === slot.slotIndex) {
        btn.classList.add("selected");
      }

      const rb = rarityBadgeInfo(slot.rarity);
      const slotNameText = (slot.card && slot.card.uniqueId && slot.card.title) ? slot.card.title : slot.displayName;
      btn.appendChild(el("span", "gear-slot-tag", slot.slotLabel));
      btn.appendChild(el("span", `badge ${rb.badgeCls}`, rb.text));
      btn.appendChild(el("span", `gear-item-name ${rb.textCls}`, slotNameText));
      if (slot.requirementMet === false) {
        btn.appendChild(el("span", "badge badge-req-fail", "요구 미달"));
      }
      if (slot.isVirtual && (!gear.engineRing2 || slot.slotIndex === 9)) {
        const unBtn = el("span", "badge badge-req-fail", "해제");
        unBtn.title = "가상 장착 해제";
        unBtn.onclick = (e) => {
          e.stopPropagation();
          window.poeSendCommand({
            op: slot.slotIndex === 9 ? "gearUnequipBelt" : "gearUnequipRing2",
            reqId: window.poeNextReqId(),
          });
        };
        btn.appendChild(unBtn);
      }

      btn.onclick = () => {
        pendingStampBaseFormId = 0;
        selectedRef = {
          source: "equipped",
          slotIndex: slot.slotIndex,
          baseFormId: slot.baseFormId,
          uniqueId: slot.uniqueId,
          equipped: true,
        };
        renderAll();
      };
      equippedList.appendChild(btn);
    }
  }

  function renderBagList(gear) {
    bagList.textContent = "";
    const bag = (gear && gear.bagItems) || [];
    bagCountEl.textContent = `${bag.length}종`;
    if (bag.length === 0) {
      bagList.appendChild(el("div", "section-sub", "가방에 제작 가능한 무기·방어구·장신구가 없습니다."));
      return;
    }

    for (const item of bag) {
      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "gear-row";
      if (
        selectedRef &&
        selectedRef.source === "bag" &&
        selectedRef.baseFormId === item.baseFormId &&
        selectedRef.uniqueId === item.uniqueId &&
        Boolean(selectedRef.equipped) === Boolean(item.equipped)
      ) {
        btn.classList.add("selected");
      }

      const rb = rarityBadgeInfo(item.rarity);
      const itemNameText = (item.card && item.card.uniqueId && item.card.title) ? item.card.title : item.displayName;
      btn.appendChild(el("span", "gear-slot-tag", item.slotLabel));
      btn.appendChild(el("span", `badge ${rb.badgeCls}`, rb.text));
      btn.appendChild(el("span", `gear-item-name ${rb.textCls}`, itemNameText));
      if (item.equipped) {
        btn.appendChild(el("span", "badge badge-tracked", item.isVirtualEquipped ? "가상장착" : "장착"));
      } else if (item.isRing && !gear.engineRing2) {
        const eqR2 = el("span", "badge badge-aura", "반지2");
        eqR2.title = "가상 반지2 칸에 장착";
        eqR2.onclick = (e) => {
          e.stopPropagation();
          window.poeSendCommand({
            op: "gearEquipRing2",
            reqId: window.poeNextReqId(),
            baseFormId: item.baseFormId,
            uniqueId: item.uniqueId || 0,
          });
        };
        btn.appendChild(eqR2);
      } else if (item.isBelt) {
        const eqBelt = el("span", "badge badge-aura", "허리띠 장착");
        eqBelt.title = "가상 허리띠 칸에 장착";
        eqBelt.onclick = (e) => {
          e.stopPropagation();
          window.poeSendCommand({
            op: "gearEquipBelt",
            reqId: window.poeNextReqId(),
            baseFormId: item.baseFormId,
            uniqueId: item.uniqueId || 0,
          });
        };
        btn.appendChild(eqBelt);
      }
      if (item.count > 1) {
        btn.appendChild(el("span", "inv-right", `×${item.count}`));
      }

      btn.onclick = () => {
        pendingStampBaseFormId = 0;
        selectedRef = {
          source: "bag",
          slotIndex: item.slotIndex,
          baseFormId: item.baseFormId,
          uniqueId: item.uniqueId,
          equipped: Boolean(item.equipped),
        };
        renderAll();
      };
      bagList.appendChild(btn);
    }
  }

  function renderItemCard(resolved) {
    itemCardEl.textContent = "";
    itemCardEl.className = "gear-item-card";
    if (!resolved || !resolved.item || !resolved.item.card) {
      selectedTagEl.textContent = "장비를 선택하세요";
      itemCardEl.appendChild(
        el("div", "section-sub", "왼쪽에서 착용 장비 또는 가방 장비를 선택하면 상세 어픽스와 오브 제작이 열립니다.")
      );
      return;
    }

    const item = resolved.item;
    const card = item.card;
    const rb = rarityBadgeInfo(card.rarity);
    if (card.rarity === "unique") itemCardEl.classList.add("card-unique");
    else if (card.rarity === "magic") itemCardEl.classList.add("card-magic");
    else if (card.rarity === "rare") itemCardEl.classList.add("card-rare");

    selectedTagEl.textContent = resolved.preferEquipped
      ? `장착 · ${card.slotLabel}`
      : `가방 · ${card.slotLabel}`;

    const head = el("div", "gear-card-head");
    head.appendChild(el("span", `badge ${rb.badgeCls}`, card.rarityBadge || rb.text));
    head.appendChild(el("span", `gear-card-title ${rb.textCls}`, card.title || item.displayName));
    itemCardEl.appendChild(head);

    const meta = el("div", "gear-card-meta");
    meta.appendChild(el("span", "", `부위: ${card.slotLabel}`));
    meta.appendChild(el("span", "", `아이템 레벨(iLvl): ${card.itemLevel}`));
    if (item.uniqueId > 0) {
      meta.appendChild(el("span", "", `추적 ID #${item.uniqueId}`));
    } else {
      meta.appendChild(el("span", "", "순정 일반(제작 시 1개 자동 분리)"));
    }
    itemCardEl.appendChild(meta);

    if (card.requirementText) {
      // 검수 Minor #7: ItemFormatter가 이미 '(미달 — PoE 효과 비활성)' 문구를 포함하므로 중복 접미사를 붙이지 않는다.
      const reqLine = el(
        "div",
        card.requirementMet ? "gear-card-meta" : "gear-card-meta gear-card-req-fail",
        card.requirementText
      );
      itemCardEl.appendChild(reqLine);
    }

    if (Array.isArray(card.baseStatLines) && card.baseStatLines.length > 0) {
      const baseSec = el("div", "gear-card-section");
      for (const line of card.baseStatLines) {
        baseSec.appendChild(el("div", "gear-base-line", line));
      }
      itemCardEl.appendChild(baseSec);
    }

    if (Array.isArray(card.implicitLines) && card.implicitLines.length > 0) {
      const impSec = el("div", "gear-card-section");
      for (const a of card.implicitLines) {
        const row = el("div", "gear-affix-line gear-implicit-line");
        row.appendChild(el("span", "gear-affix-badge badge-aura", a.tierBadge || "[고정]"));
        row.appendChild(el("span", "", a.textKo));
        impSec.appendChild(row);
      }
      itemCardEl.appendChild(impSec);
    }

    const affSec = el("div", "gear-card-section");
    const affixes = card.affixLines || [];
    if (affixes.length === 0) {
      affSec.appendChild(
        el("div", "section-sub", "부여된 PoE 어픽스 없음 — 진화/연금술의 오브로 어픽스를 부여할 수 있습니다.")
      );
    } else {
      for (const a of affixes) {
        const row = el("div", "gear-affix-line");
        const bCls = a.type === "prefix" ? "gear-affix-prefix" : "gear-affix-suffix";
        row.appendChild(el("span", `gear-affix-badge ${bCls}`, a.tierBadge || (a.type === "prefix" ? "[접두]" : "[접미]")));
        row.appendChild(el("span", "", a.textKo));
        affSec.appendChild(row);
      }
    }
    itemCardEl.appendChild(affSec);
  }

  function renderTokens(gear) {
    tokenListEl.textContent = "";
    const currencies = (gear && gear.currencies) || [];
    const wisdomCount = currencies[KIND_WISDOM] ? currencies[KIND_WISDOM].count : 0;
    wisdomCountEl.textContent = `감정 주문서 ${wisdomCount}개`;

    const tokens = (gear && gear.tokens) || [];
    if (tokens.length === 0) {
      tokenListEl.appendChild(el("div", "section-sub", "보유 중인 봉인 전리품 토큰이 없습니다."));
      return;
    }

    for (const tk of tokens) {
      const row = el("div", "gear-row gear-row-static");
      const rb = rarityBadgeInfo(tk.rarity);
      row.appendChild(el("span", `badge ${rb.badgeCls}`, rb.text));
      row.appendChild(el("span", "gear-slot-tag", `T${tk.tier} ${tk.slotLabel}`));
      row.appendChild(el("span", `gear-item-name ${rb.textCls}`, `${tk.displayName} ×${tk.count}`));

      const btn = el("button", "btn btn-primary", "감정");
      btn.type = "button";
      btn.disabled = wisdomCount <= 0;
      btn.onclick = () => {
        if (tk.isUniqueToken) {
          window.poeSendCommand({
            op: "gearIdentifyUnique",
            reqId: window.poeNextReqId(),
          });
        } else {
          window.poeSendCommand({
            op: "gearIdentifyToken",
            reqId: window.poeNextReqId(),
            tier: tk.tier,
            rarityCode: tk.rarityCode,
            slotGroup: tk.slotGroup,
          });
        }
      };
      row.appendChild(btn);
      tokenListEl.appendChild(row);
    }
  }

  function renderJewellerTargets(gear) {
    jewellerListEl.textContent = "";
    const currencies = (gear && gear.currencies) || [];
    const jewellerCount = currencies[KIND_JEWELLER] ? currencies[KIND_JEWELLER].count : 0;
    jewellerCountEl.textContent = `쥬얼러 오브 ${jewellerCount}개`;

    const targets = (gear && gear.jewellerTargets) || [];
    if (targets.length === 0) {
      jewellerListEl.appendChild(el("div", "section-sub", "장착 중인 스킬·발동·주문 젬이 없습니다."));
      return;
    }

    for (const t of targets) {
      const row = el("div", "gear-row gear-row-static");
      row.appendChild(el("span", "gear-item-name", t.label));
      row.appendChild(el("span", "inv-right", `소켓 ${t.socketCount}/${t.maxSockets}`));

      const btn = el("button", "btn btn-primary", t.canExpand ? "+1 소켓" : "최대");
      btn.type = "button";
      btn.disabled = !t.canExpand || jewellerCount <= 0;
      btn.onclick = () => {
        window.poeSendCommand({
          op: "gearApplyJeweller",
          reqId: window.poeNextReqId(),
          slotIndex: t.slotIndex,
          triggeredSpellInstanceId: t.triggeredSpellInstanceId || 0,
        });
      };
      row.appendChild(btn);
      jewellerListEl.appendChild(row);
    }
  }

  function renderCurrencies(gear, resolved) {
    currencyGridEl.textContent = "";
    const currencies = (gear && gear.currencies) || [];
    const targetItem = resolved ? resolved.item : null;
    const canFlags = targetItem && Array.isArray(targetItem.canApplyOrb) ? targetItem.canApplyOrb : null;
    const canReasons = targetItem && Array.isArray(targetItem.canApplyOrbReason) ? targetItem.canApplyOrbReason : null;

    for (const cur of currencies) {
      const isSpecial =
        cur.kind === KIND_WISDOM || cur.kind === KIND_REGRET || cur.kind === KIND_JEWELLER;

      if (isSpecial) {
        const box = el("div", "orb-btn orb-btn-special");
        const top = el("div", "orb-top");
        top.appendChild(el("span", "orb-name", cur.koName));
        top.appendChild(el("span", "orb-count", `×${cur.count}`));
        box.appendChild(top);
        const roleNote =
          cur.kind === KIND_WISDOM
            ? "봉인 토큰 감정에서 사용"
            : cur.kind === KIND_REGRET
              ? "패시브 트리 회수에서 사용"
              : "젬 소켓 확장에서 사용";
        box.appendChild(el("div", "orb-desc", roleNote));
        currencyGridEl.appendChild(box);
        continue;
      }

      const btn = document.createElement("button");
      btn.type = "button";
      btn.className = "orb-btn";
      const canApply = Boolean(targetItem && canFlags && canFlags[cur.kind]);
      btn.disabled = cur.count <= 0 || !canApply;
      if (cur.count <= 0) {
        btn.title = `${cur.koDesc || ""} (보유 수량 부족)`;
      } else if (!canApply && canReasons && canReasons[cur.kind]) {
        btn.title = canReasons[cur.kind];
      } else {
        btn.title = cur.koDesc || "";
      }

      const top = el("div", "orb-top");
      top.appendChild(el("span", "orb-name", cur.koName));
      top.appendChild(el("span", "orb-count", `×${cur.count}`));
      btn.appendChild(top);
      btn.appendChild(el("div", "orb-desc", cur.koDesc || ""));

      btn.onclick = () => {
        if (!targetItem) return;
        if ((targetItem.uniqueId || 0) === 0 && selectedRef && selectedRef.source === "bag") {
          pendingStampBaseFormId = targetItem.baseFormId;
        }
        window.poeSendCommand({
          op: "gearApplyOrb",
          reqId: window.poeNextReqId(),
          orbKind: cur.kind,
          baseFormId: targetItem.baseFormId,
          uniqueId: targetItem.uniqueId || 0,
          preferEquipped: Boolean(resolved && resolved.preferEquipped),
        });
      };
      currencyGridEl.appendChild(btn);
    }
  }

  function renderGearStats(data) {
    gearStatsGrid.textContent = "";
    const s = data && data.stats;
    if (!s) return;
    const rows = [
      ["힘 / 민첩 / 지능", `${s.str} / ${s.dex} / ${s.intel}`],
      ["PoE 생명력 / 마나", `${s.poeMaxLife} / ${s.poeMaxMana}`],
      ...(s.stunThreshold != null ? [["기절 한계치", s.stunThreshold], ["물리 가시 피해", s.physicalThorns]] : []),
      ["에너지 보호막", `${s.esCurrent} / ${s.esMax}`],
      ["방어도 / 회피", `${s.armour} / ${s.evasion}`],
      ["화염 / 냉기 저항", `${s.fireResist}% / ${s.coldResist}%`],
      ["번개 / 카오스 저항", `${s.lightningResist}% / ${s.chaosResist}%`],
      ["공격/주문 막기", `${s.attackBlock ?? 0}% / ${s.spellBlock ?? 0}%`],
      ["주문 억제", `${s.spellSuppression ?? 0}%`],
      ["생명력 재생 / 이속", `${s.lifeRegenPerSec ?? 0}/초 · +${s.incMovementSpeedPct ?? 0}%`],
    ];
    for (const [k, v] of rows) {
      const row = el("div", "stat-row");
      row.appendChild(el("span", "stat-k", k));
      row.appendChild(el("span", "stat-v", v));
      gearStatsGrid.appendChild(row);
    }
  }

  function renderCharms(gear) {
    if (!charmsListEl) return;
    charmsListEl.textContent = "";
    const ch = gear && gear.charms;
    if (!ch) return;
    const unlocked = Number(ch.unlockedSlots || 0);
    if (charmsUnlockedEl) {
      charmsUnlockedEl.textContent = `개방 ${unlocked} / 3칸`;
    }

    const bagCounts = Array.isArray(ch.bagCounts) ? ch.bagCounts : [];
    const availBagCharms = bagCounts.filter((c) => Number(c.count || 0) > 0);

    for (const sl of ch.slots || []) {
      const row = el("div", `gear-row gear-row-static${sl.locked ? " empty" : ""}`);
      row.appendChild(el("span", "gear-slot-tag", `참 ${sl.slotIndex + 1}`));
      if (sl.occupied) {
        row.appendChild(el("span", "gear-item-name", `${sl.koName} (${sl.charges}/${sl.maxCharges})`));
        if (sl.locked) {
          row.appendChild(el("span", "badge badge-req-fail", "잠김"));
        } else if (sl.active) {
          row.appendChild(el("span", "badge btn-aura-on", "발동"));
        }
        // 검수 m6: 벨트 축소로 잠긴 칸의 참도 언제든 회수할 수 있게 해제 버튼 상시 제공
        const btnUn = el("button", "btn btn-danger", "회수");
        btnUn.type = "button";
        btnUn.onclick = () => {
          window.poeSendCommand({
            op: "gearUnequipCharm",
            reqId: window.poeNextReqId(),
            slotIndex: sl.slotIndex,
          });
        };
        row.appendChild(btnUn);
      } else if (sl.locked) {
        row.appendChild(el("span", "section-sub", "(잠김 — 허리띠 등급/희귀도 필요)"));
      } else if (availBagCharms.length > 0) {
        const sel = document.createElement("select");
        sel.className = "link-select";
        for (const bc of availBagCharms) {
          const opt = document.createElement("option");
          opt.value = String(bc.kind);
          opt.textContent = `${bc.koName} ×${bc.count}`;
          sel.appendChild(opt);
        }
        const btnEq = el("button", "btn btn-primary", "장착");
        btnEq.type = "button";
        btnEq.onclick = () => {
          window.poeSendCommand({
            op: "gearEquipCharm",
            reqId: window.poeNextReqId(),
            slotIndex: sl.slotIndex,
            charmKind: parseInt(sel.value, 10),
          });
        };
        row.appendChild(sel);
        row.appendChild(btnEq);
      } else {
        row.appendChild(el("span", "section-sub", "(비어 있음 — 가방에 참 없음)"));
      }
      charmsListEl.appendChild(row);
    }
  }

  // ==== 세대 1 장비 탭(결정 571) ====
  // 왼쪽 착용 장비 인형과 가방, 가운데 고른 장비와 토큰 감정, 오른쪽 오브 제작, 아래 능력치 한 줄. 자료는 패널의 gen1Gear.
  // 0.25초 갱신에도 누르던 단추와 초점이 흔들리지 않게, 구역마다 보이는 자료가 같으면 다시 그리지 않는다.
  const g2Root = document.getElementById("tab-panel-gear2");
  const g2EqNote = document.getElementById("g2-eq-note");
  const g2Doll = document.getElementById("g2-doll");
  const g2Charms = document.getElementById("g2-charms");
  const g2BagLabel = document.getElementById("g2-bag-label");
  const g2BagPages = document.getElementById("g2-bag-pages");
  const g2Bag = document.getElementById("g2-bag");
  const g2BagNote = document.getElementById("g2-bag-note");
  const g2ItemTag = document.getElementById("g2-item-tag");
  const g2ItemChanges = document.getElementById("g2-item-changes");
  const g2Item = document.getElementById("g2-item");
  const g2Wisdom = document.getElementById("g2-wisdom");
  const g2TokenPages = document.getElementById("g2-token-pages");
  const g2Tokens = document.getElementById("g2-tokens");
  const g2Craft = document.getElementById("g2-craft");
  const g2ModeItem = document.getElementById("g2-mode-item");
  const g2ModeGem = document.getElementById("g2-mode-gem");
  const g2Currency = document.getElementById("g2-currency");
  const g2GemMode = document.getElementById("g2-gem-mode");
  const g2GemList = document.getElementById("g2-gem-list");
  const g2GemPages = document.getElementById("g2-gem-pages");
  const g2Jeweller = document.getElementById("g2-jeweller");
  const g2CraftName = document.getElementById("g2-craft-name");
  const g2Tiers = document.getElementById("g2-tiers");
  const g2CraftResult = document.getElementById("g2-craft-result");
  const g2CraftMessage = document.getElementById("g2-craft-message");
  const g2CraftNeed = document.getElementById("g2-craft-need");
  const g2CraftUse = document.getElementById("g2-craft-use");
  const g2CraftCancel = document.getElementById("g2-craft-cancel");
  const g2ResultLines = document.getElementById("g2-result-lines");
  const g2Locked = document.getElementById("g2-locked");
  const g2Strip = document.getElementById("g2-strip");

  // { source: "equipped", slotIndex } | { source: "bag", baseFormId, uniqueId } | { source: "charm", slotIndex }
  let g2Selected = null;
  let g2BagHover = ""; // 마우스나 초점이 놓인 가방 장비
  let g2SlotHover = -1; // 마우스나 초점이 놓인 착용 칸
  // 쪽 번호. null이면 고른 것이 있는 쪽을 보인다.
  let g2BagPage = null;
  let g2GemPage = null;
  let g2TokenPage = 0;
  let g2CharmPage = 0;
  let g2TokenError = null; // { key, message } 감정 거절을 그 토큰 행에 붙인다.
  // 진행 중인 감정 요청 { reqId, key, timer }. 응답은 op·reqId가 같을 때만 이 요청의 것으로 본다.
  let g2InFlight = null;
  // 감정 성공 응답이 알려 준 새 장비 { baseFormId, uniqueId }. 가방 목록에 나타나면 고른다.
  let g2AwaitCreated = null;
  // 게임이 응답하지 않고 버린 요청(예: 같은 요청 번호)으로 버튼이 영영 잠기지 않게 하는 안전 시간.
  const G2_REQUEST_TIMEOUT_MS = 8000;
  // 두 모드가 오브 선택과 결과 줄을 공유한다. 사용 성공 뒤에는 패널 자료를 받아 같은 대상으로 다시 판정한다.
  let g2CraftMode = "item";
  let g2CraftState = null;
  let g2CraftHighlight = null; // 마지막 사용의 대상과 쓰기 직전 장비 카드 또는 젬 소켓 수
  let g2OrbTier = {}; // 오브 종류 → 마지막으로 고른 등급의 화폐 ID
  let g2GemSelected = null; // { slotIndex, bagUniqueId, gemId }

  const RARITY_LABEL = { normal: "일반", magic: "매직", rare: "희귀", unique: "고유" };

  // 장비 칸. 번호는 게임의 장비 칸 번호, ghost는 빈 칸에 흐리게 보일 그림.
  const G2_SLOTS = [
    { index: 0, area: "main", label: "주무기", ghost: "sword" },
    { index: 2, area: "helm", label: "투구", ghost: "helm_heavy" },
    { index: 1, area: "off", label: "보조장비", ghost: "shield_heavy" },
    { index: 3, area: "body", label: "갑옷", ghost: "body_heavy" },
    { index: 4, area: "gloves", label: "장갑", ghost: "gloves_heavy" },
    { index: 5, area: "boots", label: "신발", ghost: "boots_heavy" },
    { index: 6, area: "amulet", label: "목걸이", ghost: "amulet_yellow" },
    { index: 7, area: "ring1", label: "반지 1", ghost: "ring_gold" },
    { index: 8, area: "ring2", label: "반지 2", ghost: "ring_gold" },
    { index: 9, area: "belt", label: "허리띠", ghost: "belt_leather" },
  ];
  const G2_BIG_AREAS = new Set(["main", "off", "body"]);
  const RING2 = 8;
  const BELT = 9;
  const ONE_HAND = ["sword", "dagger", "axe", "mace", "staff"];
  const TWO_HAND = ["greatsword", "battleaxe", "warhammer", "bow", "crossbow"];

  // 장신구와 주얼은 PoE 베이스의 보석과 재질로 그림을 고른다. 첫 줄 base는 베이스를 모를 때 쓴다.
  const G2_BASE_ART = {
    ring: { base: "iron", Abyssal_Signet: "purple", Amethyst_Ring: "purple", Biostatic_Ring: "green", Emerald_Ring: "green",
      Gold_Ring: "gold", Kinetic_Ring: "yellow", Lazuli_Ring: "blue", Mnemonic_Ring: "blue", Oneiric_Ring: "purple",
      Pearl_Ring: "pearl", Prismatic_Ring: "pearl", Ruby_Ring: "red", Sapphire_Ring: "blue", Topaz_Ring: "yellow",
      Two_Stone_Ring_FourRing13a: "red", Two_Stone_Ring_FourRing13b: "blue", Two_Stone_Ring_FourRing13c: "yellow", Vitalic_Ring: "red" },
    amulet: { base: "yellow", Azure_Amulet: "blue", Bloodstone_Amulet: "red", Crimson_Amulet: "red", Jade_Amulet: "green",
      Lapis_Amulet: "blue", Lunar_Amulet: "pearl", Pearlescent_Amulet: "pearl", Stellar_Amulet: "blue" },
    belt: { base: "leather", Heavy_Belt: "heavy", Mail_Belt: "heavy", Ornate_Belt: "heavy", Plate_Belt: "heavy",
      Fine_Belt: "cloth", Invoking_Belt: "cloth", Linen_Belt: "cloth", Long_Belt: "cloth" },
    jewel: { base: "ruby", Emerald: "emerald", Ruby: "ruby", Sapphire: "sapphire" },
  };

  function artName(art, baseId) {
    const byBase = G2_BASE_ART[art];
    return byBase ? `${art}_${byBase[String(baseId || "").replace("base.", "")] || byBase.base}` : art;
  }

  function entryArt(entry) {
    return artName(entry.art, entry.item && entry.item.baseId);
  }

  // big이 아니면 128px 판(s/)을 쓴다. 오브는 한 크기뿐이다.
  function gearPic(name, big) {
    const img = el("img");
    img.alt = "";
    img.draggable = false;
    img.src = `img/gear/${big || name.startsWith("orb_") ? "" : "s/"}${name}.png`;
    return img;
  }

  // 게임이 장비의 3D를 찍어 보내는 그림(poeUpdateGearPictures). 폼 ID로 찾는다.
  let shots = { live: false, ready: {}, failed: new Set() };

  function shotState(formId) {
    if (shots.ready[formId]) return shots.ready[formId].small;
    return shots.live && formId && !shots.failed.has(formId) ? "loading" : "";
  }

  // 찍은 그림이 있으면 그것을, 찍지 못하는 장비면 종류별 그림을 쓴다. 찍는 동안은 종류별 그림을 흐리게 보인다.
  function itemPic(formId, fallback, big) {
    const img = gearPic(fallback, big);
    if (formId) img.dataset.form = formId;
    const shot = shots.ready[formId];
    if (shot) img.src = big ? shot.big : shot.small;
    else if (shotState(formId) === "loading") img.classList.add("is-loading");
    return img;
  }

  // 세대 1(콘텐츠 세대 1 이상)은 장착 장비·감정·화폐 화면(tab-panel-gear2)을 쓴다. 세대 값을 안 보내는 예전 자료는 제작이 꺼졌는지로 본다.
  function isGen1View(data) {
    const f = data && data.contentFeatures;
    if (!f) return false;
    if (typeof f.contentGeneration === "number") return f.contentGeneration >= 1;
    return f.crafting === false;
  }

  function rarityClass(rarity) {
    return RARITY_LABEL[rarity] ? `rarity-${rarity}` : "rarity-normal";
  }

  function tokenKey(tk) {
    if (tk.jewelFormId) return `jewel:${tk.jewelFormId}`;
    return `${tk.tier}:${tk.rarityCode}:${tk.slotGroup}:${tk.isUniqueToken ? 1 : 0}`;
  }

  function fmt(value, digits) {
    const n = Number(value);
    if (!Number.isFinite(n)) return "0";
    const d = digits === undefined ? 0 : digits;
    // 소수 끝의 0은 지운다(1.50 → 1.5).
    return String(Number(n.toFixed(d)));
  }

  // 문장이 없는 줄(팩에서 사라진 옵션 등)은 내부 ID 대신 사용자 문구로 보인다.
  function lineText(line) {
    if (!line) return "";
    return line.textKo || line.text || "알 수 없는 속성";
  }

  function g2Data() {
    return (lastData && lastData.gen1Gear) || null;
  }

  function virtualSlotsOn(g) {
    const f = (lastData && lastData.contentFeatures) || {};
    return Boolean(g && g.virtual && g.charms && f.virtualSlots && f.charms);
  }

  function sameItem(a, b) {
    return Boolean(a && b) && a.baseFormId === b.baseFormId && a.uniqueId === b.uniqueId;
  }

  function wornEntry(g, slotIndex) {
    return ((g && g.equippedSlots) || []).find((s) => s.slotIndex === slotIndex) || null;
  }

  // 착용 중이라 인형에 이미 보이는 장비는 가방에 다시 보이지 않는다. 고유 번호가 없는 장비는 같은 것인지 알 수 없어 둔다.
  function g2BagRows(g) {
    const worn = (g && g.equippedSlots) || [];
    return ((g && g.bagItems) || []).filter((b) => !(b.uniqueId > 0 && worn.some((s) => sameItem(s, b))));
  }

  function resolveG2Selection(g) {
    if (!g) return null;
    const eq = g.equippedSlots || [];
    const bag = g2BagRows(g);
    if (g2AwaitCreated) {
      // 게임이 알려 준 식별자와 같은 장비만 고른다(알림이 패널 자료보다 먼저 오면 다음 갱신까지 기다린다).
      const created = bag.find((b) => sameItem(b, g2AwaitCreated));
      if (created) {
        g2AwaitCreated = null;
        g2Selected = { source: "bag", baseFormId: created.baseFormId, uniqueId: created.uniqueId };
        g2BagPage = null;
        // 장비가 바뀌므로 장비 화폐 쪽 선택·강조만 푼다. 쥬얼러는 대상 젬이 그대로라 둔다.
        if (g2CraftState && g2CraftState.kind === "item") clearCraftSelection();
        if (g2CraftHighlight && g2CraftHighlight.kind === "item") g2CraftHighlight = null;
        return { kind: "bag", entry: created };
      }
    }
    if (g2Selected && g2Selected.source === "charm" && virtualSlotsOn(g)) {
      return { kind: "charm", slotIndex: g2Selected.slotIndex, entry: null };
    }
    if (g2Selected && g2Selected.source === "bag") {
      const item = bag.find((b) => sameItem(b, g2Selected));
      if (item) return { kind: "bag", entry: item };
      // 고른 가방 장비를 입으면 그 칸을 이어서 보인다.
      const worn = g2Selected.uniqueId > 0 && eq.find((s) => sameItem(s, g2Selected));
      g2Selected = worn ? { source: "equipped", slotIndex: worn.slotIndex } : null;
    }
    if (g2Selected && g2Selected.source === "equipped") {
      const entry = wornEntry(g, g2Selected.slotIndex);
      return { kind: entry ? "equipped" : "empty", slotIndex: g2Selected.slotIndex, entry };
    }
    if (eq.length > 0) {
      g2Selected = { source: "equipped", slotIndex: eq[0].slotIndex };
      return { kind: "equipped", slotIndex: eq[0].slotIndex, entry: eq[0] };
    }
    if (bag.length > 0) {
      g2Selected = { source: "bag", baseFormId: bag[0].baseFormId, uniqueId: bag[0].uniqueId };
      return { kind: "bag", entry: bag[0] };
    }
    g2Selected = null;
    return null;
  }

  function selectG2(next) {
    g2AwaitCreated = null;
    // 이미 고른 칸을 다시 누르면 고른 오브, 기다리는 응답, '방금 바뀐 것'을 그대로 둔다.
    if (JSON.stringify(g2Selected) === JSON.stringify(next)) {
      renderG2();
      return;
    }
    g2Selected = next;
    g2SlotError = null;
    clearCraftSelection();
    g2CraftHighlight = null;
    renderG2();
  }

  // 요구치: 레벨은 유배자 레벨, 능력치는 PoE 힘·민첩·지능과 비교한다.
  function requirementParts(req) {
    if (!req) return [];
    const stats = (lastData && lastData.stats) || {};
    const level = Number(lastData && lastData.exileLevel) || 0;
    const parts = [
      ["레벨", Number(req.level) || 0, level],
      ["힘", Number(req.str) || 0, Number(stats.str) || 0],
      ["민첩", Number(req.dex) || 0, Number(stats.dex) || 0],
      ["지능", Number(req.int) || 0, Number(stats.intel) || 0],
    ];
    return parts.filter(([, need]) => need > 0).map(([label, need, have]) => ({ label, need, have, met: have >= need }));
  }

  // 옵션 없는 장비에 처음 오브를 쓰면 생길 능력치 요구치. "요구치 감소" 옵션이 붙으면 실제는 더 낮다. 이미 PoE 장비면 비어 있다.
  function craftNeeds(entry) {
    return requirementParts(entry && entry.item && entry.item.craftRequirements);
  }

  function requirementLine(label, parts) {
    const line = el("p", "g2-reqs", label);
    for (const p of parts) {
      const req = el("span", p.met ? "" : "is-unmet", p.label);
      req.appendChild(el("b", "", fmt(p.need)));
      if (!p.met) req.append(` (지금 ${fmt(p.have)})`);
      line.appendChild(req);
    }
    return line;
  }

  function isTracked(entry, kind) {
    return kind === "equipped" ? Boolean(entry.tracked) : entry.tracked !== false;
  }

  function bagUnmet(entry) {
    return Boolean(entry.item) && entry.tracked !== false && requirementParts(entry.item.requirements).some((p) => !p.met);
  }

  // ---- 구역 그리기 ----
  const g2Drawn = new WeakMap(); // 구역 → 마지막으로 그린 자료

  function drawSection(node, inputs, render) {
    const signature = JSON.stringify(inputs);
    if (g2Drawn.get(node) === signature) return;
    g2Drawn.set(node, signature);
    const focusKey = node.contains(document.activeElement) ? document.activeElement.dataset.focus : "";
    node.textContent = "";
    render();
    if (!focusKey) return;
    const target = Array.from(node.querySelectorAll("[data-focus]")).find((n) => n.dataset.focus === focusKey && !n.disabled);
    if (target) target.focus({ preventScroll: true });
  }

  function g2Button(className, focusKey, onClick, text) {
    const btn = el("button", className, text);
    btn.type = "button";
    btn.dataset.focus = focusKey;
    btn.onclick = () => { if (!btn.disabled) onClick(); };
    return btn;
  }

  // 좁은 창에서는 덜 중요한 말을 뺀다. is-wide는 sk-narrow에서, is-long은 sk-small에서 숨는다(style.css).
  function shortable(node, parts) {
    for (const [text, cls] of parts) node.appendChild(cls ? el("span", cls, text) : document.createTextNode(text));
    return node;
  }

  const isShort = () => Boolean(g2Root.closest(".sk-short"));

  // 구역 높이에 들어가는 줄 수. 줄 높이와 간격은 CSS가 창 크기에 맞춰 정한다.
  function rowsThatFit(node) {
    const style = getComputedStyle(node);
    const row = parseFloat(style.getPropertyValue("--row")) || 1;
    const gap = parseFloat(style.getPropertyValue("--gap")) || 0;
    return Math.max(1, Math.floor((node.clientHeight + gap + 0.5) / (row + gap)));
  }

  function pageOf(page, selectedIndex, size, count) {
    const last = Math.max(0, Math.ceil(count / size) - 1);
    return Math.min(last, page === null ? Math.max(0, Math.floor(selectedIndex / size)) : page);
  }

  function renderPages(nav, page, pages, onPage) {
    drawSection(nav, [page, pages], () => {
      nav.classList.toggle("hidden", pages <= 1);
      if (pages <= 1) return;
      const step = (label, delta) => {
        const btn = g2Button("g2-btn", `page:${delta}`, () => onPage(page + delta), label);
        btn.disabled = page + delta < 0 || page + delta >= pages;
        return btn;
      };
      nav.append(step("이전", -1), el("span", "", `${page + 1} / ${pages}`), step("다음", 1));
    });
  }

  function turnPageByWheel(list, nav) {
    list.addEventListener("wheel", (e) => {
      const next = nav.querySelector(`[data-focus="page:${Math.sign(e.deltaY)}"]`);
      if (!next) return;
      e.preventDefault();
      next.click();
    }, { passive: false });
  }
  turnPageByWheel(g2Bag, g2BagPages);
  turnPageByWheel(g2Tokens, g2TokenPages);
  turnPageByWheel(g2GemList, g2GemPages);

  // ---- 왼쪽: 인형·호신부·가방 ----
  function holdsTwoHander(g) {
    const main = wornEntry(g, 0);
    return Boolean(main) && TWO_HAND.includes(main.art);
  }

  function renderG2Doll(g, resolved) {
    const worn = (g && g.equippedSlots) || [];
    const unmet = worn.filter((s) => s.requirementMet === false).length;
    g2EqNote.textContent = unmet > 0 ? `요구치 미달 ${unmet}개` : "";
    const selected = resolved && (resolved.kind === "equipped" || resolved.kind === "empty") ? resolved.slotIndex : -1;
    drawSection(g2Doll, [selected, worn.map((s) => [s.slotIndex, s.art, shotState(s.baseFormId), s.displayName, s.tracked, s.requirementMet,
      s.item && [s.item.name, s.item.rarity, s.item.baseId]])], () => {
      for (const def of G2_SLOTS) {
        const entry = wornEntry(g, def.index);
        const btn = g2Button("g2-slot", `slot:${def.index}`, () => pickSlot(def.index));
        btn.dataset.slot = def.area;
        const on = def.index === selected;
        btn.classList.toggle("is-selected", on);
        btn.setAttribute("aria-pressed", String(on));
        const art = el("span", "g2-slot-art");
        const item = entry && entry.item;
        let name = def.label;
        if (entry) {
          name = item ? item.name : entry.displayName;
          if (item) btn.classList.add(`r-${item.rarity}`);
          art.appendChild(itemPic(entry.baseFormId, entryArt(entry), G2_BIG_AREAS.has(def.area)));
          if (entry.requirementMet === false) btn.appendChild(shortable(el("span", "g2-flag"), [["요구치 ", "is-wide"], ["미달"]]));
          else if (!entry.tracked) btn.appendChild(el("span", "g2-flag is-raw", "옵션 없음"));
        } else {
          btn.classList.add("is-empty");
          // 방패를 흐리게 그리면 방패를 들 수 있는 칸으로 읽힌다.
          if (def.index === 1 && holdsTwoHander(g)) name = "양손 무기 사용 중";
          else art.appendChild(gearPic(def.ghost, G2_BIG_AREAS.has(def.area)));
        }
        btn.setAttribute("aria-label", entry ? `${def.label}: ${name}` : `${def.label}: ${name === def.label ? "비어 있음" : name}`);
        const point = (value) => () => {
          if (value < 0 && g2SlotHover !== def.index) return;
          g2SlotHover = value;
          renderG2();
        };
        btn.onmouseenter = btn.onfocus = point(def.index);
        btn.onmouseleave = btn.onblur = point(-1);
        btn.appendChild(art);
        btn.appendChild(el("span", `g2-slot-name ${item ? rarityClass(item.rarity) : ""}`, name));
        g2Doll.appendChild(btn);
      }
    });
  }

  // 빈 칸을 고르면 그 칸에 맞는 가방 장비만 밝게 하고, 맞는 것이 처음 나오는 쪽으로 넘긴다. 순서는 바꾸지 않는다.
  function pickSlot(slotIndex) {
    const g = g2Data();
    if (!wornEntry(g, slotIndex)) {
      const first = g2BagRows(g).findIndex((b) => fitsSlot(b, slotIndex));
      if (first >= 0) g2BagPage = Math.floor(first / g2BagSize());
    }
    selectG2({ source: "equipped", slotIndex });
  }

  function fitsSlot(entry, slotIndex) {
    const art = String(entry.art || "");
    if (slotIndex === 0) return ONE_HAND.includes(art) || TWO_HAND.includes(art);
    if (slotIndex === 1) return art.startsWith("shield_") || ONE_HAND.includes(art);
    const part = { 2: "helm_", 3: "body_", 4: "gloves_", 5: "boots_", 6: "amulet", 7: "ring", 8: "ring", 9: "belt" }[slotIndex];
    return art.startsWith(part);
  }

  // 가방 장비와 견줄 착용 장비가 있는 칸.
  function matchingSlot(entry) {
    if (String(entry.art || "").startsWith("shield_")) return 1;
    const def = G2_SLOTS.find((s) => s.index !== 1 && fitsSlot(entry, s.index));
    return def ? def.index : -1;
  }

  function charmState(slot) {
    if (Number(slot.remainingSec) > 0) return `발동 중 ${fmt(slot.remainingSec, 1)}초`;
    return `충전 ${fmt(slot.charges)} / ${fmt(slot.chargesMax)}`;
  }

  function charmArt(charmId) {
    return `charm_${String(charmId).replace("charm.", "").toLowerCase()}`;
  }

  function renderG2Charms(g, resolved) {
    const on = virtualSlotsOn(g);
    const charms = on ? g.charms : { slots: [], unlockedSlots: 0 };
    const selected = resolved && resolved.kind === "charm" ? resolved.slotIndex : -1;
    g2Charms.classList.toggle("hidden", !on);
    drawSection(g2Charms, [selected, charms.unlockedSlots, charms.slots.map((s) => [s.charmId, s.name, charmState(s), shotState(s.baseFormId)])], () => {
      charms.slots.forEach((slot, i) => {
        const locked = i >= charms.unlockedSlots;
        const btn = g2Button("g2-charm", `charm:${i}`, () => selectG2({ source: "charm", slotIndex: i }));
        btn.classList.toggle("is-selected", i === selected);
        btn.classList.toggle("is-empty", !slot.charmId);
        btn.setAttribute("aria-pressed", String(i === selected));
        btn.appendChild(slot.charmId ? itemPic(slot.baseFormId, charmArt(slot.charmId)) : gearPic("charm_golden"));
        const body = shortable(el("span", "g2-charm-body"), slot.charmId ? [[slot.name.replace(/ 호신부$/, "")], [" 호신부", "is-wide"]]
          : locked ? [["잠긴 칸"]] : [["빈 "], ["호신부 ", "is-wide"], ["칸"]]);
        if (slot.charmId) body.appendChild(el("small", Number(slot.remainingSec) > 0 ? "is-active" : "", charmState(slot)));
        btn.appendChild(body);
        g2Charms.appendChild(btn);
      });
    });
  }

  function g2BagSize() {
    return 6 * rowsThatFit(g2Bag);
  }

  function bagKey(entry) {
    return `${entry.baseFormId}:${entry.uniqueId}`;
  }

  function renderG2Bag(g, resolved) {
    const rows = g2BagRows(g);
    const size = g2BagSize();
    const selectedIndex = resolved && resolved.kind === "bag" ? rows.indexOf(resolved.entry) : -1;
    const page = pageOf(g2BagPage, selectedIndex, size, rows.length);
    const shown = rows.slice(page * size, page * size + size);
    const wanted = resolved && resolved.kind === "empty" ? resolved.slotIndex : -1;
    // 화폐 제작이 켜지면 기록 없는 가방 장비도 대상이라 목록 이름을 넓힌다.
    g2BagLabel.textContent = `${g && g.crafting ? "가방 장비" : "감정한 장비"}${rows.length > 0 ? ` ${rows.length}개` : ""}`;
    renderPages(g2BagPages, page, Math.ceil(rows.length / size), (next) => { g2BagPage = next; renderG2(); });
    drawSection(g2Bag, [Boolean(g), g && g.crafting, selectedIndex - page * size, wanted, shown.map((b) => [bagKey(b), b.art, shotState(b.baseFormId), b.displayName,
      b.count, bagUnmet(b), b.item && [b.item.name, b.item.rarity, b.item.baseId]])], () => {
      if (rows.length === 0) {
        g2Bag.appendChild(el("p", "g2-empty", !g ? "장비 정보를 불러오는 중입니다." : g.crafting
          ? "가방에 PoE 장비로 쓸 무기·방어구가 없습니다."
          : "감정한 장비가 없습니다. 봉인 토큰을 감정하면 여기에 보입니다."));
      }
      shown.forEach((entry, i) => {
        const key = bagKey(entry);
        const btn = g2Button("g2-tile", `tile:${key}`, () => {
          if (selectedIndex === page * size + i) return;
          g2BagPage = page;
          selectG2({ source: "bag", baseFormId: entry.baseFormId, uniqueId: entry.uniqueId });
        });
        const on = selectedIndex === page * size + i;
        btn.classList.toggle("is-selected", on);
        btn.classList.toggle("is-off", wanted >= 0 && !fitsSlot(entry, wanted));
        btn.setAttribute("aria-pressed", String(on));
        btn.setAttribute("aria-label", bagNoteText(entry));
        if (entry.item) btn.classList.add(`r-${entry.item.rarity}`);
        btn.appendChild(itemPic(entry.baseFormId, entryArt(entry)));
        if (Number(entry.count) > 1) btn.appendChild(el("span", "g2-count", fmt(entry.count)));
        if (bagUnmet(entry)) btn.appendChild(el("b", "g2-low", "!"));
        const point = (value) => () => {
          if (!value && g2BagHover !== key) return;
          g2BagHover = value;
          renderG2BagNote(g, shown, wanted);
        };
        btn.onmouseenter = btn.onfocus = point(key);
        btn.onmouseleave = btn.onblur = point("");
        g2Bag.appendChild(btn);
      });
    });
    renderG2BagNote(g, shown, wanted);
  }

  function bagNoteText(entry) {
    const item = entry.item;
    const parts = [item ? item.name : entry.displayName];
    if (item) parts.push(entry.tracked === false ? "옵션 없음" : RARITY_LABEL[item.rarity] || "일반");
    if (entry.equipped) parts.push("착용 중");
    if (bagUnmet(entry)) parts.push("요구치 미달");
    return parts.join(" · ");
  }

  // 칸에 이름이 잘리거나 빠지는 장비도 가리키면 여기에 전체 이름이 나온다.
  function renderG2BagNote(g, shown, wanted) {
    const slot = g && wornEntry(g, g2SlotHover);
    const hover = slot || shown.find((b) => bagKey(b) === g2BagHover);
    const text = !hover ? "" : slot ? [slot.item ? slot.item.name : slot.displayName, slot.requirementMet === false ? "요구치 미달" : ""].filter(Boolean).join(" · ")
      : bagNoteText(hover);
    drawSection(g2BagNote, [hover ? [text, hover.item && hover.item.rarity] : [wanted, shown.some(bagUnmet)]], () => {
      if (hover) {
        g2BagNote.appendChild(el("span", hover.item ? rarityClass(hover.item.rarity) : "", text));
      } else if (wanted >= 0) {
        g2BagNote.textContent = `${G2_SLOTS.find((s) => s.index === wanted).label} 칸에 맞는 장비만 밝게 보입니다.`;
      } else if (shown.some(bagUnmet)) {
        g2BagNote.append(el("b", "g2-low", "!"), " 요구치 미달");
      }
    });
  }

  // ---- 가운데: 고른 장비 ----
  function figuresOf(local) {
    if (!local) return [];
    const figures = [];
    const n = (key) => Number(local[key]) || 0;
    const range = (label, min, max) => figures.push({ label, text: `${fmt(min)}–${fmt(max)}`, value: (min + max) / 2, digits: 1 });
    const single = (label, value, digits, unit) => figures.push({ label, text: `${fmt(value, digits)}${unit || ""}`, value, digits, unit });
    if (n("weaponAttackRate") > 0) {
      const packets = [["물리 피해", n("weaponPhysMin"), n("weaponPhysMax")], ["화염 피해", n("localFlatFireMin"), n("localFlatFireMax")],
        ["냉기 피해", n("localFlatColdMin"), n("localFlatColdMax")], ["번개 피해", n("localFlatLightningMin"), n("localFlatLightningMax")]];
      packets.forEach(([label, min, max], i) => { if (i === 0 || max > 0) range(label, min, max); });
      single("치명타 확률", n("weaponCritChance"), 2, "%");
      single("초당 공격", n("weaponAttackRate"), 2);
      single("초당 피해", packets.reduce((sum, [, min, max]) => sum + (min + max) / 2, 0) * n("weaponAttackRate"), 1);
    }
    for (const [label, key, unit] of [["방어도", "armour"], ["회피", "evasion"], ["에너지 보호막", "energyShield"], ["막기 확률", "blockChance", "%"]]) {
      if (n(key) > 0) single(label, n(key), 0, unit);
    }
    return figures;
  }

  // 쓰기 직전 수치가 있으면 '이전'과, 가방 장비면 같은 부위의 착용 장비와 견준다.
  function compareFigures(local, before, worn) {
    const now = figuresOf(local);
    const base = before || worn;
    if (!base) return now.map((f) => ({ ...f, note: "", tone: "" }));
    const old = figuresOf(base);
    const rows = now.concat(old.filter((o) => !now.some((f) => f.label === o.label))
      .map((o) => ({ ...o, text: o.unit ? `0${o.unit}` : "0", value: 0 })));
    return rows.map((f) => {
      const prev = old.find((o) => o.label === f.label);
      const diff = f.value - (prev ? prev.value : 0);
      const delta = fmt(Math.abs(diff), f.digits);
      const same = before ? Boolean(prev) && prev.text === f.text : delta === "0";
      const tone = same || diff === 0 ? "" : diff > 0 ? "is-up" : "is-down";
      if (before) return { ...f, tone, note: same ? "" : `이전 ${prev ? prev.text : `0${f.unit || ""}`}` };
      return { ...f, tone, note: same ? "착용 중과 같음" : `착용 중보다 ${diff > 0 ? "+" : "−"}${delta}${f.unit || ""}` };
    });
  }

  // 같은 문장을 먼저 짝짓고, 남은 줄은 같은 ID끼리(고정 속성처럼 ID가 없는 줄도) 순서대로 짝지어 수치만 바뀐 줄을 가린다.
  function craftChanges(lines, before) {
    const remaining = before.slice();
    const key = (line) => line.affixId || "";
    const take = (test) => {
      const index = remaining.findIndex(test);
      return index < 0 ? null : remaining.splice(index, 1)[0];
    };
    const fresh = lines.filter((line) => !take((old) => key(old) === key(line) && lineText(old) === lineText(line)));
    const changes = fresh.map((line) => {
      const old = take((o) => key(o) === key(line));
      return { kind: old ? "changed" : "new", line, old };
    });
    return changes.concat(remaining.map((line) => ({ kind: "gone", line })));
  }

  // 문장이 같고 숫자만 다르면 '48% → 49%'처럼 바뀐 숫자에만 이전 값을 붙인다.
  function changeText({ line, old }) {
    const text = lineText(line);
    if (!old) return text;
    const number = /[+−-]?\d+(?:\.\d+)?(?:~\d+(?:\.\d+)?)?%?/g;
    const was = lineText(old);
    if (was.replace(number, "#") !== text.replace(number, "#")) return `${was} → ${text}`;
    const numbers = was.match(number) || [];
    let i = 0;
    return text.replace(number, (now) => {
      const prev = numbers[i++];
      return prev === now ? now : `${prev} → ${now}`;
    });
  }

  // 마지막 사용이 지금 고른 장비에 남긴 변화. 다른 장비를 고르면 없다.
  function itemChanges(resolved) {
    const highlight = g2CraftHighlight;
    const target = itemTargetOf(resolved);
    if (!highlight || highlight.kind !== "item" || !highlight.before || !sameTarget(highlight.target, target)) return null;
    const item = resolved.entry.item;
    return craftChanges(item.implicit || [], highlight.before.implicit || [])
      .concat(craftChanges(item.affixes || [], highlight.before.affixes || []));
  }

  // 한 옵션이 여러 줄이면 같은 affixId로 온다. 옵션 하나를 칸 하나로 묶는다.
  function groupAffixes(lines) {
    const groups = [];
    for (const line of lines || []) {
      const last = groups[groups.length - 1];
      if (last && line.affixId && last[0].affixId === line.affixId) last.push(line);
      else groups.push([line]);
    }
    return groups;
  }

  // 접두·접미 칸 수. 고유 장비는 칸이 정해져 있지 않다.
  function affixCap(entry, item) {
    if (item.rarity === "magic") return 1;
    if (item.rarity !== "rare") return 0;
    return entry.isJewel || entry.art === "jewel" ? 2 : 3;
  }

  // 오른쪽 '방금 바뀐 것'에 줄이 다 들어가지 않으면 이전 값과 사라진 옵션을 가운데 옵션 칸에 적는다. 낮은 창은 늘 그렇다.
  let g2ResultCut = false;
  const showsBefore = () => isShort() || g2ResultCut;

  function optionCell(lines, changes) {
    const cell = el("div", "g2-opt");
    const changeOf = (line) => changes.find((c) => c.line === line);
    for (const line of lines) {
      const row = el("div", "", showsBefore() && changeOf(line) ? changeText(changeOf(line)) : lineText(line));
      // 팩에서 사라져 문장이 없는 옵션만 효과가 없다고 단정할 수 있다.
      if (!line.text && !line.textKo) row.appendChild(el("small", "", "효과 미적용"));
      cell.appendChild(row);
    }
    cell.classList.toggle("is-new", lines.some(changeOf));
    return cell;
  }

  function optionColumn(title, note, cells) {
    const column = el("div", "g2-opt-col");
    const head = el("h3", "", title);
    if (note) head.appendChild(el("span", "", note));
    column.appendChild(head);
    column.append(...cells);
    return column;
  }

  function appendOptions(entry, item, changes) {
    const groups = groupAffixes(item.affixes);
    const box = el("div", "g2-opts");
    if (item.rarity === "unique") {
      const half = Math.ceil(groups.length / 2);
      const cells = groups.map((lines) => optionCell(lines, changes));
      box.append(optionColumn("고유 속성", "", cells.slice(0, half)), optionColumn("\u00a0", "", cells.slice(half)));
    } else {
      const cap = affixCap(entry, item);
      for (const [type, title] of [["prefix", "접두 옵션"], ["suffix", "접미 옵션"]]) {
        const mine = groups.filter((lines) => (lines[0].type === "prefix") === (type === "prefix"));
        const cells = mine.map((lines) => optionCell(lines, changes));
        for (let i = mine.length; i < cap; i += 1) cells.push(el("div", "g2-opt is-open", "빈 칸"));
        box.appendChild(optionColumn(title, `${mine.length} / ${cap}`, cells));
      }
    }
    if (showsBefore()) {
      for (const { line } of changes.filter((c) => c.kind === "gone")) {
        const gone = el("p", "g2-gone", "사라짐 ");
        gone.appendChild(el("s", "", lineText(line)));
        box.appendChild(gone);
      }
    }
    g2Item.appendChild(box);
  }

  function heroShell(picture, rarity, name, nameClass, ghost) {
    const hero = el("div", "g2-hero");
    const pic = el("div", `g2-pic ${rarity ? `r-${rarity}` : ""} ${ghost ? "is-ghost" : ""}`);
    pic.appendChild(picture);
    const body = el("div", "g2-hero-body");
    body.appendChild(el("h2", `g2-item-name ${nameClass || ""}`, name));
    hero.append(pic, body);
    g2Item.appendChild(hero);
    return body;
  }

  function appendSlotError(body, area) {
    if (g2SlotError && g2SlotError.area === area) body.appendChild(el("p", "g2-warn", g2SlotError.message));
  }

  function slotButton(label, focusKey, area, cmd) {
    const btn = g2Button("g2-btn is-large", focusKey, () => sendSlotCommand(area, cmd), label);
    btn.disabled = Boolean(g2SlotRequest);
    return btn;
  }

  // 반지 2와 허리띠는 이 화면에서 끼운다. 나머지는 스카이림 인벤토리에서 입는다.
  function appendWearActions(body, g, resolved) {
    const entry = resolved.entry;
    const v = virtualSlotsOn(g) ? g.virtual : null;
    const row = el("div", "g2-hero-act");
    if (resolved.kind === "equipped") {
      if (v && resolved.slotIndex === RING2 && !v.engineRing2) row.appendChild(slotButton("해제", "act:off", "virtual", { op: "gearUnequipRing2" }));
      if (v && resolved.slotIndex === BELT) row.appendChild(slotButton("해제", "act:off", "virtual", { op: "gearUnequipBelt" }));
    } else {
      const ids = { baseFormId: entry.baseFormId, uniqueId: entry.uniqueId };
      const has = (list) => (list || []).some((c) => sameItem(c, entry));
      if (v && !v.engineRing2 && has(v.ring2Candidates)) {
        row.appendChild(slotButton(v.ring2.occupied ? "반지 2와 바꾸기" : "반지 2에 장착", "act:on", "virtual", { op: "gearEquipRing2", ...ids }));
      } else if (v && has(v.beltCandidates)) {
        row.appendChild(slotButton(v.belt.occupied ? "허리띠 바꾸기" : "허리띠 장착", "act:on", "virtual", { op: "gearEquipBelt", ...ids }));
      } else {
        body.appendChild(el("p", "g2-hero-sub", entry.isJewel
          ? "패시브 트리의 주얼 소켓에 끼워 씁니다." : "착용은 스카이림 인벤토리에서 합니다."));
      }
    }
    if (row.firstChild) body.appendChild(row);
    appendSlotError(body, "virtual");
  }

  function renderEntry(g, resolved) {
    const entry = resolved.entry;
    const item = entry.item || null;
    const tracked = isTracked(entry, resolved.kind);
    const body = heroShell(itemPic(entry.baseFormId, entryArt(entry), true), item && item.rarity, item ? item.name : entry.displayName, item ? rarityClass(item.rarity) : "");
    if (!item) {
      body.appendChild(el("p", "g2-hero-sub", "감정하지 않은 장신구에는 PoE 수치가 붙지 않습니다. 봉인 토큰을 감정해 얻은 반지와 목걸이만 수치가 있습니다."));
      appendWearActions(body, g, resolved);
      return;
    }
    body.appendChild(el("p", "g2-hero-sub", [tracked ? RARITY_LABEL[item.rarity] || "일반" : "옵션 없음", `아이템 레벨 ${fmt(item.itemLevel)}`,
      entry.displayName === item.name ? "" : entry.displayName].filter(Boolean).join(" · ")));
    const parts = requirementParts(item.requirements);
    if (parts.length > 0) body.appendChild(requirementLine("요구치", parts));
    const needs = g.crafting ? craftNeeds(entry) : [];
    if (needs.length > 0) body.appendChild(requirementLine("오브를 쓰면 기본 요구치", needs));
    if (resolved.kind === "equipped" && entry.requirementMet === false) {
      body.appendChild(el("p", "g2-warn", "요구치가 모자라 이 장비의 PoE 수치가 적용되지 않고 있습니다."));
    } else if (resolved.kind === "bag" && bagUnmet(entry)) {
      body.appendChild(el("p", "g2-warn", "요구치가 모자라 입어도 PoE 수치가 적용되지 않습니다."));
    }
    appendWearActions(body, g, resolved);

    const changes = itemChanges(resolved);
    const before = changes ? g2CraftHighlight.before.local : null;
    const wornSlot = resolved.kind === "bag" && !entry.isJewel ? wornEntry(g, matchingSlot(entry)) : null;
    const figures = compareFigures(item.local, before, wornSlot && wornSlot.item && wornSlot.item.local);
    if (figures.length > 0) {
      // 오브를 쓰면 '이전' 줄이 생긴다. 그때 그림과 옵션이 밀리지 않게 자리를 미리 비워 둔다.
      if (g.crafting && !figures.some((f) => f.note)) figures[0].note = "\u00a0";
      const row = el("div", `g2-figures ${figures.length > 5 ? "is-many" : ""}`);
      for (const f of figures) {
        const cell = el("div", "g2-figure", f.label);
        cell.appendChild(el("b", "", f.text));
        if (f.note) cell.appendChild(el("small", f.tone, f.note));
        row.appendChild(cell);
      }
      g2Item.appendChild(row);
    }

    const changed = (changes || []).map((c) => c.line);
    const facts = [];
    for (const line of item.implicit || []) {
      // 고정 속성의 rollable은 '계산에 들어감'과 같다.
      facts.push(["고정 속성", lineText(line) + (line.rollable === false ? " (효과 미적용)" : ""), changed.includes(line)]);
    }
    // 착용한 갑옷의 재질과 담금질이 위의 방어 수치에 이미 곱해져 있다.
    const scale = item.armourScale;
    if (scale) facts.push(["재질 배율", `×${Number(scale.material).toFixed(2)}`]);
    if (scale && scale.qualityPct > 0) facts.push(["담금질 품질", `+${fmt(scale.qualityPct, 0)}%`]);
    const mult = Number(item.local && item.local.weaponDamageMult) || 0;
    if (mult > 0 && Number(item.local.weaponAttackRate) > 0) facts.push(["기본 공격 피해", `×${fmt(mult, 2)}`]);
    // 합계가 이미 보이는 줄 하나와 같으면 같은 말을 두 번 적지 않는다.
    const critBonus = Number(item.local && item.local.critDamageBonusPct) > 0 ? `+${fmt(item.local.critDamageBonusPct, 2)}%` : "";
    const sameLine = (line) => lineText(line) === `치명타 피해 보너스 ${critBonus}`;
    if (critBonus && !(item.implicit || []).concat(item.affixes || []).some(sameLine)) facts.push(["치명타 피해 보너스", critBonus]);
    if (facts.length > 0) {
      const list = el("div", "g2-facts");
      for (const [label, text, isNew] of facts) {
        const fact = el("span", isNew ? "is-new" : "");
        fact.append(el("i", "", label), text);
        list.appendChild(fact);
      }
      g2Item.appendChild(list);
    }

    if ((item.affixes || []).length > 0 || affixCap(entry, item) > 0) {
      appendOptions(entry, item, changes || []);
    } else {
      g2Item.appendChild(el("p", "g2-message", `${tracked ? "옵션이 없는 일반 장비입니다."
        : `옵션이 없는 스카이림 장비라 ${scale ? "재질과 " : ""}레벨 ${fmt(item.itemLevel)}에 맞춘 기본 수치만 적용됩니다.`}${g.crafting
        ? " 진화의 오브를 쓰면 매직, 연금술의 오브를 쓰면 희귀 장비가 됩니다." : ""}`));
    }
  }

  function renderEmptySlot(g, slotIndex) {
    const def = G2_SLOTS.find((s) => s.index === slotIndex);
    const body = heroShell(gearPic(def.ghost, true), "", `빈 ${def.label} 칸`, "", true);
    const fitting = g2BagRows(g).filter((b) => fitsSlot(b, slotIndex)).length;
    const v = g.virtual;
    let text;
    if (slotIndex === 1 && holdsTwoHander(g)) {
      text = "양손 무기를 들고 있어 보조장비를 함께 쓸 수 없습니다.";
    } else if (slotIndex === BELT || (slotIndex === RING2 && !(v && v.engineRing2))) {
      const ring = slotIndex === RING2;
      const candidates = virtualSlotsOn(g) ? (ring ? v.ring2Candidates : v.beltCandidates) || [] : [];
      text = !virtualSlotsOn(g) ? "아직 열리지 않은 칸입니다."
        : candidates.length > 0 ? `왼쪽 가방에서 ${ring ? "반지를" : "허리띠를"} 고르면 여기에 장착할 수 있습니다.`
          : ring ? "감정한 반지가 가방에 없습니다. 봉인된 장신구 토큰을 감정하면 얻을 수 있습니다."
            : "감정한 허리띠가 가방에 없습니다. 봉인된 허리띠 토큰을 감정하면 얻을 수 있습니다.";
    } else {
      text = `착용은 스카이림 인벤토리에서 합니다. ${fitting > 0 ? `가방에 맞는 장비가 ${fitting}개 있습니다.` : "가방에 맞는 장비가 없습니다."}`;
    }
    body.appendChild(el("p", "g2-hero-sub", text));
    appendSlotError(body, "virtual");
  }

  function renderCharmSlot(g, index) {
    const charms = g.charms;
    const slot = charms.slots[index] || {};
    const locked = index >= charms.unlockedSlots;
    const filled = Boolean(slot.charmId);
    const body = heroShell(filled ? itemPic(slot.baseFormId, charmArt(slot.charmId), true) : gearPic("charm_golden", true), "",
      filled ? slot.name : `${locked ? "잠긴" : "빈"} 호신부 칸`, "", !filled);
    if (filled) {
      body.appendChild(el("p", "g2-hero-sub", `${slot.triggerText} ${fmt(slot.durationSec, 1)}초 동안 ${slot.effectText}`));
      const active = Number(slot.remainingSec) > 0;
      const bar = el("span", "g2-charge-bar");
      const fill = el("span", `g2-charge-fill ${active ? "is-active" : ""}`);
      fill.style.width = `${Math.min(100, (Math.max(0, Number(slot.charges) || 0) / Math.max(1, Number(slot.chargesMax) || 1)) * 100)}%`;
      bar.appendChild(fill);
      body.append(bar, el("p", "g2-hero-sub", [active ? charmState(slot) : "", `충전 ${fmt(slot.charges)} / ${fmt(slot.chargesMax)}`,
        `발동할 때 ${fmt(slot.chargesUsed, 2)} 소모`].filter(Boolean).join(" · ")));
      const act = el("div", "g2-hero-act");
      act.appendChild(slotButton("해제", "act:off", "charm", { op: "gearUnequipGen1Charm", slotIndex: index }));
      body.appendChild(act);
    } else {
      body.appendChild(el("p", "g2-hero-sub", locked ? "호신부 칸이 더 많은 허리띠를 차면 열립니다."
        : "호신부는 조건이 맞으면 저절로 발동합니다. 아래에서 골라 장착하세요. 새로 장착하면 충전 0에서 시작합니다."));
    }
    appendSlotError(body, "charm");

    const bag = Array.isArray(charms.bag) ? charms.bag : [];
    if (bag.length === 0) {
      g2Item.appendChild(el("p", "g2-message", "가방에 호신부가 없습니다. 매직 이상의 몬스터를 처치하면 떨어집니다."));
      return;
    }
    const head = el("div", "g2-charm-bag-head");
    const title = el("h3", "", "가방 호신부");
    if (filled) title.appendChild(el("span", "", "바꾸면 충전 0에서 시작합니다."));
    const pages = el("nav", "g2-pages");
    head.append(title, pages);
    const list = el("div", "g2-charm-bag");
    g2Item.append(head, list);
    // 다 들어가지 않으면 그림과 줄을 줄이고, 그래도 넘치면 쪽으로 나눈다.
    if (bag.length > rowsThatFit(list)) {
      list.classList.add("is-many");
      g2Item.className = "g2-item is-tight is-tighter";
    }
    const size = rowsThatFit(list);
    const page = pageOf(g2CharmPage, 0, size, bag.length);
    renderPages(pages, page, Math.ceil(bag.length / size), (next) => { g2CharmPage = next; renderG2(); });
    turnPageByWheel(list, pages);
    for (const charm of bag.slice(page * size, page * size + size)) {
      const row = el("div", "g2-charm-row");
      const text = el("span", "g2-row-body");
      text.append(el("b", "", `${charm.name}${Number(charm.count) > 1 ? ` ×${fmt(charm.count)}` : ""}`),
        el("small", "", `${charm.triggerText} ${charm.effectText}`));
      row.append(itemPic(charm.baseFormId, charmArt(charm.charmId)), text);
      if (!locked) {
        const btn = slotButton(filled ? "바꾸기" : "장착", `act:charm:${charm.charmId}`, "charm", { op: "gearEquipGen1Charm", slotIndex: index, charmId: charm.charmId });
        btn.classList.remove("is-large");
        row.appendChild(btn);
      }
      list.appendChild(row);
    }
  }

  function itemHeadText(resolved) {
    if (!resolved) return "";
    if (resolved.kind === "charm") return `호신부 ${resolved.slotIndex + 1}번 칸`;
    if (resolved.kind === "bag") return resolved.entry.equipped ? "가방 · 착용 중" : "가방";
    const label = G2_SLOTS.find((s) => s.index === resolved.slotIndex).label;
    return resolved.kind === "equipped" ? `착용 중 · ${label}` : label;
  }

  function renderG2Item(g, resolved) {
    const changes = itemChanges(resolved);
    g2ItemTag.textContent = itemHeadText(resolved);
    const count = (kind) => (changes || []).filter((c) => c.kind === kind).length;
    drawSection(g2ItemChanges, [count("new"), count("changed"), count("gone")], () => {
      if (count("new")) g2ItemChanges.appendChild(el("span", "", `새 옵션 ${count("new")}줄`));
      if (count("changed")) g2ItemChanges.appendChild(el("span", "", `수치 바뀜 ${count("changed")}줄`));
      if (count("gone")) g2ItemChanges.appendChild(el("span", "is-gone", `사라짐 ${count("gone")}줄`));
    });

    const kind = resolved && resolved.kind;
    const s = (lastData && lastData.stats) || {};
    const v = g && g.virtual;
    const inputs = [Boolean(g), kind, g2Item.clientHeight, g2Item.clientWidth, g2SlotError, Boolean(g2SlotRequest), virtualSlotsOn(g), g && g.crafting];
    if (kind === "charm") {
      const slot = g.charms.slots[resolved.slotIndex];
      inputs.push(resolved.slotIndex, slot, g.charms.unlockedSlots, g.charms.bag, g2CharmPage,
        [slot].concat(g.charms.bag).map((c) => c && shotState(c.baseFormId)));
    } else if (kind === "empty") {
      inputs.push(resolved.slotIndex, holdsTwoHander(g), g2BagRows(g).filter((b) => fitsSlot(b, resolved.slotIndex)).length,
        v && [v.engineRing2, (v.ring2Candidates || []).length, (v.beltCandidates || []).length]);
    } else if (kind) {
      const worn = kind === "bag" ? wornEntry(g, matchingSlot(resolved.entry)) : null;
      inputs.push(resolved.slotIndex, resolved.entry, shotState(resolved.entry.baseFormId), changes, showsBefore(), worn && worn.item && worn.item.local, lastData.exileLevel, s.str, s.dex, s.intel,
        v && [v.engineRing2, v.ring2 && v.ring2.occupied, v.belt && v.belt.occupied,
          (v.ring2Candidates || []).concat(v.beltCandidates || []).some((c) => sameItem(c, resolved.entry))]);
    }
    // 같은 장비를 다시 그릴 때(오브 사용, 호신부 충전)는 보던 자리를 지킨다.
    const shown = JSON.stringify([kind, resolved && resolved.slotIndex, kind === "bag" && bagKey(resolved.entry)]);
    const scrollTop = g2Item.dataset.shown === shown ? g2Item.scrollTop : 0;
    g2Item.dataset.shown = shown;
    drawSection(g2Item, inputs, () => {
      g2Item.className = "g2-item";
      g2Item.style.removeProperty("--hero");
      if (!g) {
        g2Item.appendChild(el("p", "g2-message", "장비 정보를 불러오는 중입니다."));
      } else if (!resolved) {
        g2Item.appendChild(el("p", "g2-message", "보여 줄 장비가 없습니다. 장비를 입거나 봉인 토큰을 감정하면 수치를 볼 수 있습니다."));
      } else if (kind === "charm") {
        renderCharmSlot(g, resolved.slotIndex);
      } else if (kind === "empty") {
        renderEmptySlot(g, resolved.slotIndex);
      } else {
        renderEntry(g, resolved);
      }
      // 옵션이 길어 조금 넘치면 넘친 만큼만 그림을 줄인다. 더 넘치면 칸도 줄이고, 그래도 넘칠 때만 스크롤한다.
      const fits = () => g2Item.scrollHeight <= g2Item.clientHeight;
      const base = `g2-item ${g2Item.querySelector(".g2-figures.is-many") ? "has-many" : g2Item.querySelector(".g2-charm-bag.is-many") ? "is-tight is-tighter" : ""}`;
      g2Item.className = base;
      const pic = g2Item.querySelector(".g2-hero .g2-pic");
      if (pic && !fits()) {
        const side = pic.offsetHeight - (g2Item.scrollHeight - g2Item.clientHeight);
        if (side >= pic.offsetHeight * 0.64) g2Item.style.setProperty("--hero", `${side}px`);
      }
      if (!fits()) {
        g2Item.style.removeProperty("--hero");
        for (const level of ["is-tight", "is-tight is-tighter", "is-tight is-tighter is-scroll"]) {
          g2Item.className = `${base} ${level}`;
          if (fits()) break;
        }
      }
      g2Item.scrollTop = scrollTop;
    });
  }

  // ---- 가운데 아래: 봉인 토큰과 주얼 감정 ----
  function identifyToken(tk, key) {
    if (!tk.canIdentify || g2InFlight) return;
    const reqId = window.poeNextReqId();
    // 고유 토큰은 따로 감정한다(예전 제작 화면과 같은 명령).
    const op = tk.jewelFormId ? "gearIdentifyJewel" : tk.isUniqueToken ? "gearIdentifyUnique" : "gearIdentifyToken";
    g2TokenError = null;
    g2AwaitCreated = null;
    g2InFlight = {
      selectedAtRequest: g2Selected,
      reqId,
      op,
      key,
      timer: setTimeout(() => {
        if (g2InFlight && g2InFlight.reqId === reqId) {
          g2InFlight = null;
          g2TokenError = { key, message: "게임이 응답하지 않았습니다. 다시 시도하세요." };
          renderG2();
        }
      }, G2_REQUEST_TIMEOUT_MS),
    };
    renderG2();
    window.poeSendCommand(tk.jewelFormId ? { op, reqId, baseFormId: tk.jewelFormId } : tk.isUniqueToken ? { op, reqId } : {
      op,
      reqId,
      tier: tk.tier,
      rarityCode: tk.rarityCode,
      slotGroup: tk.slotGroup,
    });
  }

  function renderG2Tokens(g) {
    const tokens = (g && g.tokens) || [];
    const wisdom = Math.max(0, Number(g && g.wisdomCount) || 0);
    g2Wisdom.textContent = g ? `감정 주문서 ${fmt(wisdom)}장` : "";
    g2Wisdom.classList.toggle("is-warn", Boolean(g) && wisdom <= 0);
    const columns = getComputedStyle(g2Tokens).getPropertyValue("--cols").trim() === "1" ? 1 : 2;
    const size = columns * rowsThatFit(g2Tokens);
    const page = pageOf(g2TokenPage, 0, size, tokens.length);
    const shown = tokens.slice(page * size, page * size + size);
    renderPages(g2TokenPages, page, Math.ceil(tokens.length / size), (next) => { g2TokenPage = next; renderG2(); });
    drawSection(g2Tokens, [Boolean(g), shown, shown.map((tk) => shotState(tk.jewelFormId)), g2TokenError, g2InFlight && g2InFlight.key], () => {
      if (tokens.length === 0) {
        g2Tokens.appendChild(el("p", "g2-empty", g ? "감정할 토큰이나 주얼이 없습니다. 몬스터를 처치하면 떨어집니다." : "불러오는 중입니다."));
      }
      for (const tk of shown) {
        const key = tokenKey(tk);
        const error = g2TokenError && g2TokenError.key === key ? g2TokenError.message : "";
        const blocked = !tk.canIdentify && tk.disabledReason;
        const row = el("div", `g2-token ${blocked ? "is-off" : ""}`);
        row.appendChild(tk.jewelFormId ? itemPic(tk.jewelFormId, artName("jewel", tk.baseId)) : gearPic(`token_${tk.rarity === "normal" ? "magic" : tk.rarity}`));
        const body = el("span", "g2-row-body");
        const name = tk.jewelFormId ? tk.displayName : tk.isUniqueToken ? "고유 장비" : tk.slotLabel;
        body.appendChild(el("b", rarityClass(tk.jewelFormId ? "normal" : tk.rarity), `${name}${Number(tk.count) > 1 ? ` ×${fmt(tk.count)}` : ""}`));
        const about = tk.jewelFormId ? "주얼" : tk.isUniqueToken ? "봉인 토큰" : `${RARITY_LABEL[tk.rarity] || "일반"} · T${tk.tier}`;
        body.appendChild(el("small", error ? "g2-token-error" : blocked ? "g2-token-reason" : "", error || blocked || about));
        row.appendChild(body);
        if (!blocked) {
          const btn = g2Button("g2-btn", `token:${key}`, () => identifyToken(tk, key), g2InFlight && g2InFlight.key === key ? "감정 중…" : "감정");
          btn.setAttribute("aria-label", `${tk.displayName || name} 감정`);
          // 감정 하나가 끝나기 전에는 모든 감정 버튼을 잠근다(같은 주문서·토큰을 두 번 쓰는 입력 방지).
          btn.disabled = !tk.canIdentify || Boolean(g2InFlight);
          row.appendChild(btn);
        }
        g2Tokens.appendChild(row);
      }
    });
  }

  // ---- 오른쪽: 화폐·쥬얼러 ----
  const G2_CRAFT_OPS = { item: "gearApplyGen1Currency", gem: "gearApplyGen1Jeweller" };
  // 오브 칸 순서와 설명. rarities·needs는 못 쓰는 오브를 흐리게 보이는 데만 쓰고, 실제 판정은 게임이 한다.
  // rarities는 쓸 수 있어 밝게 보일 등급이다. 기회의 오브는 고유 장비가 들어오기 전(P5-5)이라 게임이 늘 거절한다.
  const G2_ORBS = [
    { action: "transmute", rarities: ["normal"], text: "일반 장비를 매직으로 바꾸고 옵션 1개를 붙입니다." },
    { action: "augment", rarities: ["magic"], needs: "room", text: "매직 장비의 빈 칸에 옵션 1개를 붙입니다." },
    { action: "regal", rarities: ["magic"], text: "매직 장비를 희귀로 바꾸고 옵션 1개를 붙입니다." },
    { action: "alchemy", rarities: ["normal", "magic"], text: "일반·매직 장비를 희귀로 바꾸고 새 옵션 4개를 붙입니다. 있던 옵션은 사라집니다." },
    { action: "exalt", rarities: ["rare"], needs: "room", text: "희귀 장비의 빈 칸에 옵션 1개를 붙입니다." },
    { action: "chaos", rarities: ["rare"], needs: "option", text: "희귀 장비의 옵션 1개를 무작위로 없애고 새 옵션 1개를 붙입니다." },
    { action: "annul", rarities: ["magic", "rare"], needs: "option", text: "옵션 1개를 무작위로 없앱니다." },
    { action: "divine", rarities: ["magic", "rare", "unique"], text: "붙은 옵션의 수치를 다시 굴립니다." },
    { action: "chance", rarities: [], text: "일반 장비를 고유로 바꾸거나 부숩니다." },
  ];
  const G2_TIER_LABELS = ["일반", "상위", "완벽"];

  function clearCraftSelection() {
    if (g2CraftState) clearTimeout(g2CraftState.timer);
    g2CraftState = null;
  }

  function itemTargetOf(resolved) {
    // PoE 수치가 없는 미감정 장신구는 화폐 대상이 아니다.
    if (!resolved || !resolved.entry || !resolved.entry.item || !Number(resolved.entry.baseFormId)) return null;
    const e = resolved.entry;
    return {
      baseFormId: Number(e.baseFormId),
      uniqueId: Number(e.uniqueId) || 0,
      preferEquipped: resolved.kind === "equipped",
      slotIndex: resolved.kind === "equipped" ? e.slotIndex : -1,
    };
  }

  function gemTargetsOf(g) {
    return (g && Array.isArray(g.gemTargets)) ? g.gemTargets : [];
  }

  function resolveGemSelection(g) {
    const list = gemTargetsOf(g);
    const found = list.find((t) => sameTarget(g2GemSelected, gemTargetOf(t)));
    if (found) return found;
    g2GemSelected = gemTargetOf(list[0]);
    return list[0] || null;
  }

  function gemTargetOf(gem) {
    if (!gem) return null;
    return {
      slotIndex: gem.kind === "slot" ? gem.slotIndex : -1,
      bagUniqueId: gem.kind === "bag" ? gem.bagUniqueId : 0,
      gemId: gem.gemId,
    };
  }

  function sameTarget(a, b) {
    return Boolean(a && b) && JSON.stringify(a) === JSON.stringify(b);
  }

  function craftPendingPhase(st) {
    // 시간 초과를 표시한 뒤에도 선택이 살아 있으면 그 단계의 응답을 받을 수 있다.
    return st?.timedOutPhase || st?.phase;
  }

  function isCraftUsePhase(phase) {
    return phase === "applying" || phase === "refresh";
  }

  function waitForCraft(st) {
    clearCraftSelection();
    g2CraftState = st;
    st.timer = setTimeout(() => {
      g2CraftState = { ...st, phase: "refused", timedOutPhase: st.phase, timer: 0, message: st.phase === "refresh"
        ? "사용 후 대상 정보를 불러오지 못했습니다." : "게임이 응답하지 않았습니다. 다시 시도하세요." };
      renderG2();
    }, G2_REQUEST_TIMEOUT_MS);
  }

  function sendCraft(kind, currencyId, target, preview, before) {
    const reqId = window.poeNextReqId();
    const op = G2_CRAFT_OPS[kind];
    if (kind === "item") g2AwaitCreated = null;
    waitForCraft({ kind, currencyId, target, op, reqId, phase: preview ? "preview" : "applying", before, bagPage: g2BagPage });
    const cmd = kind === "item"
      ? { op, reqId, preview, currencyId, baseFormId: target.baseFormId, uniqueId: target.uniqueId, preferEquipped: target.preferEquipped }
      : { op, reqId, preview, currencyId, slotIndex: target.slotIndex, bagUniqueId: target.bagUniqueId };
    if (kind === "item" && target.preferEquipped) cmd.slotIndex = target.slotIndex;
    renderG2();
    window.poeSendCommand(cmd);
  }

  // 오브나 등급을 고른다. 가진 것이 없으면 설명만 보이고 게임에 묻지 않는다.
  function pickCurrency(kind, cur, target) {
    if (Number(cur.count) > 0) {
      sendCraft(kind, cur.id, target, true);
      return;
    }
    clearCraftSelection();
    g2CraftState = { kind, currencyId: cur.id, target, phase: "none", timer: 0 };
    renderG2();
  }

  function refreshCraftAfterUse() {
    const st = g2CraftState;
    const g = g2Data();
    if (craftPendingPhase(st) !== "refresh" || !g || !g.crafting) return;

    if (st.created) {
      // 성공 알림 다음에 오는 패널 자료에서 실제 기록을 찾는다. 없으면 이후 자료를 기다린다.
      const { baseFormId, uniqueId } = st.created;
      const entries = st.target.preferEquipped ? g.equippedSlots : g.bagItems;
      const entry = (entries || []).find((e) => sameItem(e, st.created) &&
        (!st.target.preferEquipped || e.slotIndex === st.target.slotIndex));
      if (!entry) return;
      // 첫 오브로 고유 번호를 새로 받은 장비는 자리가 바뀌므로 따라간다. 그사이 사용자가 쪽을 넘겼으면 그 쪽에 둔다.
      if (!st.target.preferEquipped && !sameItem(st.target, st.created)) {
        g2Selected = { source: "bag", baseFormId, uniqueId };
        if (g2BagPage === st.bagPage) g2BagPage = null;
      }
    }
    const target = st.kind === "item" ? itemTargetOf(resolveG2Selection(g)) : gemTargetOf(resolveGemSelection(g));
    if (g2CraftState !== st) return;
    const expected = st.created ? { ...st.target, ...st.created } : st.target;
    if (!sameTarget(target, expected)) {
      clearCraftSelection();
      return;
    }
    g2CraftHighlight = { kind: st.kind, target, before: st.before, currencyId: st.currencyId };
    sendCraft(st.kind, st.currencyId, target, true);
  }

  // 같은 종류의 등급(일반·상위·완벽)을 한 칸으로 묶는다.
  function orbGroups(currencies) {
    const known = G2_ORBS.map((o) => o.action);
    const actions = known.concat([...new Set(currencies.map((c) => c.action))].filter((a) => !known.includes(a)));
    return actions.map((action) => ({
      action,
      orb: G2_ORBS.find((o) => o.action === action),
      tiers: currencies.filter((c) => c.action === action)
        .sort((a, b) => (Number(a.minModLevel) || 0) - (Number(b.minModLevel) || 0) || Number(a.dropLevel) - Number(b.dropLevel)),
    })).filter((group) => group.tiers.length > 0);
  }

  function orbSuits(orb, resolved) {
    if (!orb || !itemTargetOf(resolved)) return false;
    const entry = resolved.entry;
    const rarity = isTracked(entry, resolved.kind) ? entry.item.rarity : "normal";
    if (!orb.rarities.includes(rarity)) return false;
    const options = groupAffixes(entry.item.affixes).length;
    if (orb.needs === "room") return options < affixCap(entry, entry.item) * 2;
    return orb.needs !== "option" || options > 0;
  }

  function orbButton(key, art, name, count, off, selected, disabled, onClick) {
    const btn = g2Button("g2-orb", key, onClick);
    btn.classList.toggle("is-off", off);
    btn.classList.toggle("is-none", count === 0);
    btn.classList.toggle("is-selected", selected);
    btn.setAttribute("aria-pressed", String(selected));
    btn.disabled = disabled;
    const [, stem, tail] = name.match(/^(.+?)(의 오브| 오브)?$/);
    btn.append(gearPic(art), shortable(el("span"), [[stem], [tail || "", art.startsWith("orb_jeweller") ? "is-wide" : "is-long"]]), el("i", "", fmt(count)));
    return btn;
  }

  function selectedCurrency(kind, list) {
    const st = g2CraftState;
    return st && st.kind === kind ? list.find((c) => c.id === st.currencyId) || null : null;
  }

  function renderOrbs(g, resolved) {
    const target = itemTargetOf(resolved);
    const busy = isCraftUsePhase(g2CraftState?.phase);
    const current = selectedCurrency("item", g.currencies || []);
    const groups = orbGroups(g.currencies || []);
    const suits = groups.map((group) => orbSuits(group.orb, resolved));
    drawSection(g2Currency, [target, busy, current && current.id, g2OrbTier, suits, groups.map((group) => group.tiers)], () => {
      if (groups.length === 0) g2Currency.appendChild(el("p", "g2-empty", "쓸 수 있는 화폐가 없습니다."));
      groups.forEach(({ action, tiers }, i) => {
        const total = tiers.reduce((sum, c) => sum + Math.max(0, Number(c.count) || 0), 0);
        const owned = (c) => Number(c.count) > 0;
        g2Currency.appendChild(orbButton(`orb:${action}`, `orb_${action}`, tiers[0].name, total, total === 0 || !suits[i],
          Boolean(current) && current.action === action, !target || busy, () => {
            const last = tiers.find((c) => c.id === g2OrbTier[action] && owned(c));
            pickCurrency("item", last || tiers.find(owned) || tiers[0], target);
          }));
      });
    });
  }

  function renderGems(g, gem) {
    const gems = gemTargetsOf(g);
    const target = gemTargetOf(gem);
    const busy = isCraftUsePhase(g2CraftState?.phase);
    const highlight = g2CraftHighlight && g2CraftHighlight.kind === "gem" ? g2CraftHighlight : null;
    const size = rowsThatFit(g2GemList);
    const page = pageOf(g2GemPage, gems.indexOf(gem), size, gems.length);
    const shown = gems.slice(page * size, page * size + size);
    renderPages(g2GemPages, page, Math.ceil(gems.length / size), (next) => { g2GemPage = next; renderG2(); });
    drawSection(g2GemList, [shown, target, highlight, g.maxGemSockets], () => {
      if (gems.length === 0) g2GemList.appendChild(el("p", "g2-empty", "스킬 칸이나 가방에 젬이 없습니다."));
      for (const t of shown) {
        const mine = gemTargetOf(t);
        const on = sameTarget(mine, target);
        const btn = g2Button("g2-gem", `gem:${JSON.stringify(mine)}`, () => {
          if (on) return;
          g2GemSelected = mine;
          g2GemPage = page;
          clearCraftSelection();
          g2CraftHighlight = null;
          renderG2();
        });
        btn.classList.toggle("is-selected", on);
        btn.setAttribute("aria-pressed", String(on));
        btn.appendChild(window.poeGemArt.draw(t, "spell"));
        const body = el("span", "g2-row-body");
        body.append(el("b", "", t.name || t.gemId), el("small", "", `${t.kind === "slot" ? `스킬 칸 ${t.slotIndex + 1}` : "가방"} · Lv.${fmt(t.level)}`));
        btn.appendChild(body);
        const changed = highlight && sameTarget(highlight.target, mine) && highlight.before !== t.socketCount;
        btn.appendChild(el("span", changed ? "is-changed" : "", changed ? `소켓 ${fmt(highlight.before)} → ${fmt(t.socketCount)}`
          : `소켓 ${fmt(t.socketCount)} / ${fmt(g.maxGemSockets || 5)}`));
        g2GemList.appendChild(btn);
      }
    });
    const jewellers = (g.jewellers || []).slice().sort((a, b) => Number(a.targetSockets) - Number(b.targetSockets));
    const current = selectedCurrency("gem", jewellers);
    drawSection(g2Jeweller, [target, busy, current && current.id, jewellers, gem && gem.socketCount], () => {
      for (const cur of jewellers) {
        const count = Math.max(0, Number(cur.count) || 0);
        g2Jeweller.appendChild(orbButton(`orb:${cur.id}`, `orb_jeweller${cur.targetSockets}`, cur.name, count,
          count === 0 || !gem || gem.socketCount >= cur.targetSockets, cur === current, !target || busy, () => pickCurrency("gem", cur, target)));
      }
    });
  }

  function currencyText(kind, cur) {
    if (kind === "gem") return `젬의 보조 소켓을 ${fmt(cur.targetSockets)}칸으로 늘립니다.`;
    const orb = G2_ORBS.find((o) => o.action === cur.action);
    const floor = Number(cur.minModLevel) > 0 ? ` 레벨 ${fmt(cur.minModLevel)} 이상의 옵션만 붙습니다.` : "";
    return `${orb ? orb.text : ""}${floor}`;
  }

  function renderUse(g, resolved, gem) {
    const kind = g2CraftMode;
    const list = (kind === "gem" ? g.jewellers : g.currencies) || [];
    const target = kind === "gem" ? gemTargetOf(gem) : itemTargetOf(resolved);
    const st = g2CraftState && g2CraftState.kind === kind ? g2CraftState : null;
    const cur = selectedCurrency(kind, list);
    const none = Boolean(st) && !(cur && Number(cur.count) > 0);
    const busy = isCraftUsePhase(st?.phase);
    const ready = Boolean(st) && st.phase === "ready" && !none && sameTarget(st.target, target);
    const refused = Boolean(st) && !busy && !none && st.phase === "refused";

    g2CraftName.textContent = cur ? cur.name : target ? "오브를 고르세요" : "오브를 쓸 대상이 없습니다";
    const group = kind === "item" && cur ? orbGroups(list).find((o) => o.action === cur.action) : null;
    const tiers = group && group.tiers.length > 1 ? group.tiers : [];
    drawSection(g2Tiers, [tiers, cur && cur.id, busy, target], () => {
      tiers.forEach((tier, i) => {
        const btn = g2Button("g2-tier", `tier:${tier.id}`, () => {
          g2OrbTier = { ...g2OrbTier, [cur.action]: tier.id };
          if (tier !== cur) pickCurrency("item", tier, target);
        }, `${G2_TIER_LABELS[i] || i + 1} ${fmt(tier.count)}`);
        btn.setAttribute("aria-pressed", String(tier === cur));
        btn.classList.toggle("is-none", !(Number(tier.count) > 0));
        btn.disabled = busy;
        g2Tiers.appendChild(btn);
      });
    });

    let message;
    if (!target) {
      message = kind === "gem" ? "스킬 칸이나 가방에 젬이 없습니다."
        : resolved && resolved.kind === "charm" ? "호신부에는 오브를 쓸 수 없습니다."
          : resolved && (resolved.kind === "equipped" || resolved.kind === "bag") ? "감정하지 않은 장신구에는 쓸 수 없습니다." : "왼쪽에서 장비를 고르세요.";
    } else if (!st) message = kind === "gem" ? "젬과 쥬얼러 오브를 고르세요." : "지금 장비에 쓸 수 있는 오브는 밝게 보입니다. 골라도 바로 쓰이지 않습니다.";
    else if (st.phase === "applying") message = "사용하는 중…";
    else if (st.phase === "refresh") message = "사용 결과를 확인하는 중…";
    else if (none && g2CraftHighlight && g2CraftHighlight.currencyId === st.currencyId) message = "사용했습니다. 남은 오브가 없습니다.";
    else if (none) message = `${cur ? currencyText(kind, cur) : ""} 가진 오브가 0개입니다.`.trim();
    else if (refused) message = st.message || "쓸 수 없습니다.";
    else message = currencyText(kind, cur) || st.message || "쓸 수 있습니다.";
    if (g2CraftMessage.textContent !== message) g2CraftMessage.textContent = message;
    const lacking = kind === "item" && target ? craftNeeds(resolved.entry).filter((p) => !p.met).map((p) => p.label) : [];
    const need = lacking.length > 0 ? `${lacking.join("·")}이 모자랍니다. 쓰면 요구치를 채울 때까지 수치와 옵션이 모두 꺼집니다.` : "";
    if (g2CraftNeed.textContent !== need) g2CraftNeed.textContent = need;
    g2CraftNeed.classList.toggle("hidden", !need);
    g2Craft.classList.toggle("is-warned", Boolean(need));

    const name = kind === "gem" ? gem && (gem.name || gem.gemId) : target && resolved.entry.item.name;
    // 낮은 창에서는 긴 장비 이름이 잘리므로 착용 칸 이름을 쓴다.
    const slot = isShort() && kind === "item" && resolved && resolved.kind === "equipped" && G2_SLOTS.find((s) => s.index === resolved.slotIndex);
    g2CraftUse.setAttribute("aria-label", target ? `${name}에 사용` : "사용");
    drawSection(g2CraftUse, [target && name, slot && slot.label], () => {
      if (target) g2CraftUse.appendChild(el("span", "", slot ? slot.label : name));
      g2CraftUse.appendChild(document.createTextNode(target ? "에 사용" : "사용"));
    });
    g2CraftResult.classList.toggle("is-ok", ready);
    g2CraftResult.classList.toggle("is-err", refused);
    g2CraftUse.disabled = !ready;
    g2CraftUse.onclick = () => {
      if (g2CraftUse.disabled) return;
      g2CraftHighlight = null;
      sendCraft(st.kind, st.currencyId, st.target, false, kind === "gem" ? gem.socketCount : resolved.entry.item);
    };
    g2CraftCancel.disabled = !st || st.phase === "applying";
  }

  function renderResult(resolved, gem) {
    const highlight = g2CraftHighlight;
    const rows = [];
    if (g2CraftMode === "gem") {
      if (highlight && highlight.kind === "gem" && gem && sameTarget(highlight.target, gemTargetOf(gem)) && highlight.before !== gem.socketCount) {
        rows.push(["changed", "", `${gem.name || gem.gemId} 보조 소켓 ${fmt(highlight.before)} → ${fmt(gem.socketCount)}`]);
      }
    } else {
      const order = { new: 0, changed: 1, gone: 2 };
      for (const change of (itemChanges(resolved) || []).sort((a, b) => order[a.kind] - order[b.kind])) {
        rows.push([change.kind, { new: "새 옵션", changed: "", gone: "사라짐" }[change.kind], changeText(change)]);
      }
    }
    const used = Boolean(highlight) && highlight.kind === g2CraftMode;
    drawSection(g2ResultLines, [rows, used, g2ResultLines.clientHeight, g2ResultLines.clientWidth, g2CraftMode], () => {
      g2ResultCut = false;
      if (rows.length === 0) {
        g2ResultLines.appendChild(el("p", "is-none", used ? "달라진 것이 없습니다." : g2CraftMode === "gem"
          ? "늘어난 소켓이 여기에 보입니다." : "바뀐 옵션이 여기에 보입니다."));
        return;
      }
      for (const [kind, label, text] of rows) {
        const row = el("p", `is-${kind}`);
        if (label) row.appendChild(el("i", "", label));
        row.appendChild(el(kind === "gone" ? "s" : "span", "", text));
        g2ResultLines.appendChild(row);
      }
      // 자리를 넘치면 아래 줄부터 접는다. 접거나 끝이 잘린 줄의 전후는 가운데 옵션 칸에 나온다(showsBefore).
      g2ResultCut = g2ResultLines.scrollHeight > g2ResultLines.clientHeight ||
        Array.from(g2ResultLines.querySelectorAll("span, s")).some((n) => n.scrollWidth > n.clientWidth);
      const more = el("p", "is-none", "");
      for (let hidden = 1; g2ResultLines.scrollHeight > g2ResultLines.clientHeight && hidden <= rows.length; ++hidden) {
        (hidden === 1 ? g2ResultLines.lastChild : more.previousSibling).remove();
        more.textContent = hidden < rows.length ? `외 ${hidden}줄` : `바뀐 옵션 ${hidden}줄`;
        more.className = hidden < rows.length ? "is-none" : "is-changed";
        g2ResultLines.appendChild(more);
      }
    });
  }

  function renderG2Craft(g, resolved, gem) {
    const on = Boolean(g && g.crafting);
    g2Craft.classList.toggle("hidden", !on);
    g2Locked.classList.toggle("hidden", on || !g);
    if (!on) return;
    const gemMode = g2CraftMode === "gem";
    g2ModeItem.setAttribute("aria-pressed", String(!gemMode));
    g2ModeGem.setAttribute("aria-pressed", String(gemMode));
    g2Currency.classList.toggle("hidden", gemMode);
    g2GemMode.classList.toggle("hidden", !gemMode);
    if (gemMode) renderGems(g, gem);
    else renderOrbs(g, resolved);
    renderUse(g, resolved, gem);
    renderResult(resolved, gem);
  }

  for (const [mode, button] of [["item", g2ModeItem], ["gem", g2ModeGem]]) {
    button.onclick = () => {
      if (g2CraftMode === mode) return;
      g2CraftMode = mode;
      clearCraftSelection();
      renderG2();
    };
  }
  g2CraftCancel.onclick = () => {
    clearCraftSelection();
    renderG2();
  };

  // ---- 반지 2·허리띠·호신부 명령(P5-4, 계획 12.4 E7) ----
  // 게임이 한 직렬 거래로 처리하고 알림(op·reqId)으로 답한다. 거절은 고른 칸 안에 붙이고, 성공은 알림을 둔다.
  const G2_SLOT_OPS = new Set(["gearEquipRing2", "gearUnequipRing2", "gearEquipBelt", "gearUnequipBelt",
    "gearEquipGen1Charm", "gearUnequipGen1Charm"]);
  let g2SlotRequest = null; // { op, reqId, area: "virtual"|"charm", timer }
  let g2SlotError = null;   // { area, message }

  function clearSlotRequest() {
    if (g2SlotRequest && g2SlotRequest.timer) clearTimeout(g2SlotRequest.timer);
    g2SlotRequest = null;
  }

  function sendSlotCommand(area, cmd) {
    if (g2SlotRequest) return;
    const reqId = window.poeNextReqId();
    g2SlotError = null;
    g2SlotRequest = {
      op: cmd.op, reqId, area,
      timer: setTimeout(() => {
        if (g2SlotRequest && g2SlotRequest.reqId === reqId) {
          g2SlotRequest = null;
          g2SlotError = { area, message: "게임이 응답하지 않았습니다. 다시 시도하세요." };
          renderG2();
        }
      }, G2_REQUEST_TIMEOUT_MS),
    };
    renderG2();
    window.poeSendCommand({ ...cmd, reqId });
  }

  // ---- 아래 능력치 줄 ----
  function renderG2Strip() {
    const s = (lastData && lastData.stats) || {};
    const rows = [
      ["힘", s.str, "is-minor"], ["민첩", s.dex, "is-minor"], ["지능", s.intel, "is-minor"], ["생명력", s.poeMaxLife], ["최대 PoE 마나", s.poeMaxMana],
      ["에너지 보호막", s.esMax, "", `${s.esCurrent ?? 0} / `], ["방어도", s.armour], ["회피", s.evasion], ["공격 막기", `${s.attackBlock ?? 0}%`],
      ["화염", `${s.fireResist ?? 0}%`], ["냉기", `${s.coldResist ?? 0}%`], ["번개", `${s.lightningResist ?? 0}%`], ["카오스", `${s.chaosResist ?? 0}%`],
      ...(s.stunThreshold != null ? [["기절 한계치", s.stunThreshold, "is-extra"], ["물리 가시 피해", s.physicalThorns, "is-extra"]] : []),
    ];
    drawSection(g2Strip, rows, () => {
      for (const [label, value, cls, now] of rows) {
        const item = el("span", cls || "", label);
        // 좁은 창에서는 현재값을 빼고 최대값만 보인다.
        item.appendChild(shortable(el("b"), now ? [[now, "is-wide"], [String(value ?? 0)]] : [[String(value ?? 0)]]));
        g2Strip.appendChild(item);
      }
    });
  }

  function renderG2() {
    if (!lastData) return;
    const g = g2Data();
    const resolved = resolveG2Selection(g);
    const gem = resolveGemSelection(g);
    const st = g2CraftState;
    if (st) {
      const waitingForUse = isCraftUsePhase(craftPendingPhase(st));
      const target = st.kind === "item" ? itemTargetOf(resolved) : gemTargetOf(gem);
      if (!g?.crafting || (!waitingForUse && !sameTarget(st.target, target))) clearCraftSelection();
    }
    const highlight = g2CraftHighlight;
    if (highlight) {
      const target = highlight.kind === "item" ? itemTargetOf(resolved) : gemTargetOf(gem);
      if (!g?.crafting || !sameTarget(highlight.target, target)) g2CraftHighlight = null;
    }
    renderG2Doll(g, resolved);
    renderG2Charms(g, resolved);
    renderG2Bag(g, resolved);
    renderG2Tokens(g);
    renderG2Craft(g, resolved, gem);
    renderG2Item(g, resolved); // 이전 값을 적을지는 오른쪽을 그려야 안다
    renderG2Strip();
    tellShownForms();
  }

  // 게임은 화면에 보이는 장비부터 3D를 찍는다. 가진 장비가 보관 한도보다 많아도 보이는 것은 찍힌다.
  let g2ShownForms = "";
  function tellShownForms() {
    if (!isActive) return;
    const forms = [...new Set(Array.from(g2Root.querySelectorAll("img[data-form]"), (img) => Number(img.dataset.form)))];
    if (g2ShownForms === forms.join()) return;
    g2ShownForms = forms.join();
    window.poeSendCommand({ op: "gearShown", forms });
  }

  // 창 크기가 바뀌면 한 쪽에 들어가는 줄 수와 글 넘침을 다시 잰다.
  window.addEventListener("resize", () => {
    if (isActive && isGen1View(lastData)) renderG2();
  });

  function clearG2InFlight() {
    if (g2InFlight && g2InFlight.timer) clearTimeout(g2InFlight.timer);
    g2InFlight = null;
  }

  // 탭을 옮기면 조작 오류·진행 중 요청·대기 선택을 지우고, 창을 닫으면 고른 것까지 지운다(결정 308 U5).
  function clearG2Transient() {
    g2TokenError = null;
    clearG2InFlight();
    clearCraftSelection();
    g2CraftHighlight = null;
    clearSlotRequest();
    g2SlotError = null;
    g2AwaitCreated = null;
    g2BagHover = "";
    g2SlotHover = -1;
  }

  function resetG2State() {
    clearG2Transient();
    g2Selected = null;
    g2BagPage = null;
    g2GemPage = null;
    g2TokenPage = 0;
    g2CharmPage = 0;
    g2CraftMode = "item";
    g2OrbTier = {};
    g2GemSelected = null;
  }

  function renderAll() {
    if (!lastData) return;
    // 화폐 제작이 꺼진 패키지는 장착 장비·감정 화면(tab-panel-gear2)을 그린다. 아래 제작 화면은 그대로.
    if (isGen1View(lastData)) {
      renderG2();
      return;
    }
    const gear = lastData.gear;
    if (!gear || !gear.loaded) {
      equippedList.textContent = "";
      if (charmsListEl) charmsListEl.textContent = "";
      bagList.textContent = "";
      tokenListEl.textContent = "";
      jewellerListEl.textContent = "";
      currencyGridEl.textContent = "";
      gearStatsGrid.textContent = "";
      itemCardEl.textContent = "";
      itemCardEl.appendChild(el("div", "section-sub", "아이템 데이터(items.json)가 로드되지 않았습니다."));
      return;
    }

    const resolved = resolveSelection(gear);
    renderEquippedList(gear);
    renderCharms(gear);
    renderBagList(gear);
    renderItemCard(resolved);
    renderTokens(gear);
    renderJewellerTargets(gear);
    renderCurrencies(gear, resolved);
    renderGearStats(lastData);

    // 다음 갱신에서 새로 스탬핑된 아이템을 식별할 수 있도록 현재 추적 UID 집합 기록
    const nextSet = new Set();
    for (const b of gear.bagItems || []) {
      if (b.uniqueId > 0) {
        nextSet.add(bagTrackKey(b));
      }
    }
    prevTrackedBagKeySet = nextSet;
  }

  // 게임이 장비 3D를 찍을 때마다 지금 화면에 필요한 그림 전부를 다시 보낸다: { live, ready: { 폼 ID: { big, small } }, failed }
  window.poeUpdateGearPictures = (text) => {
    const data = JSON.parse(text);
    shots = { live: data.live === true, ready: data.ready || {}, failed: new Set(data.failed || []) };
    renderG2();
  };

  window.poeGearModule = {
    isGen1View,
    // 미리 보기 응답은 떠 있는 사용 성공 알림을 바꾸지 않는다. 취소한 요청의 응답도 여기서 거둔다.
    onCraftPreviewReply(ok, message, detail) {
      const st = g2CraftState;
      if (craftPendingPhase(st) === "preview" && detail.op === st.op && Number(detail.reqId) === st.reqId) {
        clearTimeout(st.timer);
        g2CraftState = { ...st, phase: ok ? "ready" : "refused", timedOutPhase: null, message, timer: 0 };
        renderG2();
        return true;
      }
      return detail.preview === true && (detail.op === G2_CRAFT_OPS.item || detail.op === G2_CRAFT_OPS.gem);
    },
    // 서버 명령 응답 알림(detail에 op·reqId·생성 장비 식별자). 진행 중인 감정 요청과 op·reqId가 같을 때만
    // 그 토큰 행에 붙인다. 감정 거절을 행에 붙였으면 true(떠 있는 알림은 app.js가 거둔다).
    onServerToast(ok, message, detail) {
      const d = detail || {};
      const st = g2CraftState;
      if (craftPendingPhase(st) === "applying" && d.op === st.op && Number(d.reqId) === st.reqId) {
        if (ok) {
          const baseFormId = Number(d.createdBaseFormId);
          const uniqueId = Number(d.createdUniqueId);
          const created = st.kind === "item" && baseFormId > 0 && uniqueId > 0 ? { baseFormId, uniqueId } : null;
          waitForCraft({ ...st, phase: "refresh", timedOutPhase: null, created });
          renderG2();
          // 바뀐 것은 '방금 바뀐 것'에 나온다. 떠 있는 알림은 아래 능력치를 가리므로 거둔다.
          return true;
        }
        clearTimeout(st.timer);
        g2CraftState = { ...st, phase: "refused", timedOutPhase: null, message: message || "쓰지 못했습니다.", timer: 0 };
        renderG2();
        return true;
      }
      // 반지2·허리띠·호신부 응답: 거절은 그 영역 아래에 붙이고 떠 있는 알림은 거둔다.
      if (g2SlotRequest && G2_SLOT_OPS.has(d.op) && d.op === g2SlotRequest.op && Number(d.reqId) === g2SlotRequest.reqId) {
        const area = g2SlotRequest.area;
        clearSlotRequest();
        g2SlotError = ok ? null : { area, message: message || "처리하지 못했습니다." };
        renderG2();
        return !ok;
      }
      const request = g2InFlight;
      if (!request || d.op !== request.op || Number(d.reqId) !== request.reqId) return false;
      clearG2InFlight();
      if (!isActive || !lastData || !isGen1View(lastData)) return false;
      if (ok) {
        g2TokenError = null;
        const baseFormId = Number(d.createdBaseFormId);
        const uniqueId = Number(d.createdUniqueId);
        // 감정 대기 중 다른 장비를 골랐거나 오브 사용 결과를 기다리는 동안에는 자동 선택을 건너뛴다.
        const maySelect = request.selectedAtRequest === g2Selected && !isCraftUsePhase(g2CraftState?.phase);
        g2AwaitCreated = maySelect && baseFormId > 0 && uniqueId > 0 ? { baseFormId, uniqueId } : null;
        renderG2();
        return false;
      }
      g2AwaitCreated = null;
      g2TokenError = { key: request.key, message: message || "감정하지 못했습니다." };
      renderG2();
      return Boolean(g2Tokens && g2Tokens.querySelector(".g2-token-error"));
    },
    // 탭을 옮기면 그 탭의 조작 오류·진행 중 요청·대기 선택을 지운다(결정 308 U5).
    clearTransientErrors: clearG2Transient,
    setActive(active) {
      isActive = Boolean(active);
      if (isActive && lastData) {
        renderAll();
      }
    },
    updateState(data) {
      lastData = data;
      if (isActive) {
        refreshCraftAfterUse();
        renderAll();
      } else {
        // 비활성 탭에서도 직전 추적 UID 집합만 최신 유지
        const nextSet = new Set();
        const bag = (data && data.gear && data.gear.bagItems) || [];
        for (const b of bag) {
          if (b.uniqueId > 0) nextSet.add(bagTrackKey(b));
        }
        prevTrackedBagKeySet = nextSet;
      }
    },
    onPanelClose() {
      isActive = false;
      lastData = null; // 다시 열 때 옛 장비로 첫 선택을 정하지 않는다
      g2ShownForms = "";
      resetG2State();
      selectedRef = null;
      pendingStampBaseFormId = 0;
      prevTrackedBagKeySet.clear();
    },
  };
})();
