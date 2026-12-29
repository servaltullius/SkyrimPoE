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
        const eqBelt = el("span", "badge badge-aura", "벨트장착");
        eqBelt.title = "가상 벨트 칸에 장착";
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
      ["에너지 실드", `${s.esCurrent} / ${s.esMax}`],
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
        row.appendChild(el("span", "section-sub", "(잠김 — 벨트 등급/희귀도 필요)"));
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

  // ==== 세대 1 장비 탭 ====
  // 장착 장비의 PoE 수치·요구치·어픽스, 감정, 오브 제작. 자료는 패널의 gen1Gear.
  // 0.25초 갱신에도 선택·스크롤·누르던 버튼이 흔들리지 않게, 보이는 자료가 같으면 다시 그리지 않는다.
  const g2Root = document.getElementById("tab-panel-gear2");
  const g2Shell = g2Root.closest(".panel-shell");
  const g2PanelToast = document.getElementById("panel-toast");
  const g2Equipped = document.getElementById("g2-equipped");
  const g2EqCount = document.getElementById("g2-eq-count");
  const g2Bag = document.getElementById("g2-bag");
  const g2BagCount = document.getElementById("g2-bag-count");
  const g2Item = document.getElementById("g2-item");
  const g2ItemTag = document.getElementById("g2-item-tag");
  const g2Wisdom = document.getElementById("g2-wisdom");
  const g2Tokens = document.getElementById("g2-tokens");
  const g2Stats = document.getElementById("g2-stats");
  const g2BagLabel = document.getElementById("g2-bag-label");
  const g2Craft = document.getElementById("g2-craft");
  const g2CraftTarget = document.getElementById("g2-craft-target");
  const g2ModeItem = document.getElementById("g2-mode-item");
  const g2ModeGem = document.getElementById("g2-mode-gem");
  const g2OrbModes = document.getElementById("g2-orb-modes");
  const g2Currency = document.getElementById("g2-currency");
  const g2CraftResult = document.getElementById("g2-craft-result");
  const g2CraftMessage = document.getElementById("g2-craft-message");
  const g2CraftUse = document.getElementById("g2-craft-use");
  const g2CraftCancel = document.getElementById("g2-craft-cancel");
  const g2GemMode = document.getElementById("g2-gem-mode");
  const g2GemList = document.getElementById("g2-gem-list");
  const g2Jeweller = document.getElementById("g2-jeweller");
  const g2LockedText = document.getElementById("g2-locked-text");
  const g2Locked = document.getElementById("g2-locked");
  const g2SlotsRoot = document.getElementById("g2-slots");
  const g2Virtual = document.getElementById("g2-virtual");
  const g2VirtualError = document.getElementById("g2-virtual-error");
  const g2CharmOpen = document.getElementById("g2-charm-open");
  const g2CharmSlots = document.getElementById("g2-charm-slots");
  const g2CharmBag = document.getElementById("g2-charm-bag");
  const g2CharmError = document.getElementById("g2-charm-error");
  const g2Scrolls = ["g2-left-scroll", "g2-item-scroll", "g2-right-scroll", "g2-tokens", "g2-orb-modes", "g2-gem-list"]
    .map((id) => document.getElementById(id))
    .filter(Boolean);

  let g2Selected = null; // { source: "equipped", slotIndex } | { source: "bag", baseFormId, uniqueId }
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
  let g2GemSelected = null; // { slotIndex, bagUniqueId, gemId }
  let g2LastSignature = "";

  const RARITY_LABEL = { normal: "일반", magic: "매직", rare: "희귀", unique: "고유" };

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

  // 문장이 없는 줄(팩에서 사라진 어픽스 등)은 내부 ID 대신 사용자 문구로 보인다.
  function lineText(line) {
    if (!line) return "";
    return line.textKo || line.text || "알 수 없는 속성";
  }

  function g2Data() {
    return (lastData && lastData.gen1Gear) || null;
  }

  function resolveG2Selection(g) {
    const eq = (g && g.equippedSlots) || [];
    const bag = (g && g.bagItems) || [];
    if (g2AwaitCreated) {
      // 게임이 알려 준 식별자와 같은 장비만 고른다(알림이 패널 자료보다 먼저 오면 다음 갱신까지 기다린다).
      const created = bag.find((b) => b.baseFormId === g2AwaitCreated.baseFormId && b.uniqueId === g2AwaitCreated.uniqueId);
      if (created) {
        g2AwaitCreated = null;
        g2Selected = { source: "bag", baseFormId: created.baseFormId, uniqueId: created.uniqueId };
        // 장비가 바뀌므로 장비 화폐 쪽 선택·강조만 푼다. 쥬얼러는 대상 젬이 그대로라 둔다.
        if (g2CraftState && g2CraftState.kind === "item") clearCraftSelection();
        if (g2CraftHighlight && g2CraftHighlight.kind === "item") g2CraftHighlight = null;
        return { kind: "bag", entry: created };
      }
    }
    if (g2Selected && g2Selected.source === "equipped") {
      // slotIndex는 장비 칸 번호다(목록 순서가 아님). 빈 칸은 목록에 없다.
      const slot = eq.find((s) => s.slotIndex === g2Selected.slotIndex);
      if (slot) return { kind: "equipped", entry: slot };
    } else if (g2Selected && g2Selected.source === "bag") {
      const item = bag.find((b) => b.baseFormId === g2Selected.baseFormId && b.uniqueId === g2Selected.uniqueId);
      if (item) return { kind: "bag", entry: item };
    }
    if (eq.length > 0) {
      g2Selected = { source: "equipped", slotIndex: eq[0].slotIndex };
      return { kind: "equipped", entry: eq[0] };
    }
    if (bag.length > 0) {
      g2Selected = { source: "bag", baseFormId: bag[0].baseFormId, uniqueId: bag[0].uniqueId };
      return { kind: "bag", entry: bag[0] };
    }
    g2Selected = null;
    return null;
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

  function requirementsMet(req) {
    return requirementParts(req).every((p) => p.met);
  }

  function appendG2Row(list, opts) {
    const btn = el("button", "g2-row");
    btn.type = "button";
    if (opts.selected) btn.classList.add("is-selected");
    if (opts.slotLabel) btn.appendChild(el("span", "g2-row-slot", opts.slotLabel));
    const body = el("span", "g2-row-body");
    body.appendChild(el("span", `g2-row-name ${opts.nameClass || ""}`, opts.name));
    if (opts.sub) body.appendChild(el("span", "g2-row-sub", opts.sub));
    btn.appendChild(body);
    const tags = el("span", "g2-row-tags");
    for (const tag of opts.tags || []) tags.appendChild(el("span", `g2-tag ${tag.cls || ""}`, tag.text));
    btn.appendChild(tags);
    btn.onclick = opts.onClick;
    list.appendChild(btn);
  }

  function itemTags(item, tracked, reqMet) {
    const tags = [];
    if (!tracked) {
      tags.push({ text: "미감정", cls: "is-faint" });
    } else if (item) {
      tags.push({ text: RARITY_LABEL[item.rarity] || "일반", cls: rarityClass(item.rarity) });
    }
    if (reqMet === false) tags.push({ text: "요구치 미달", cls: "is-danger" });
    return tags;
  }

  function renderG2Lists(g, resolved) {
    g2Equipped.textContent = "";
    g2Bag.textContent = "";
    const eq = (g && g.equippedSlots) || [];
    const bag = (g && g.bagItems) || [];
    g2EqCount.textContent = eq.length > 0 ? `${eq.length}칸` : "";
    g2BagCount.textContent = bag.length > 0 ? String(bag.length) : "";
    // 화폐 제작이 켜지면 기록 없는 가방 장비도 대상이라 목록 이름을 넓힌다.
    if (g2BagLabel) g2BagLabel.textContent = g && g.crafting ? "가방 장비" : "감정한 장비";

    if (!g) {
      g2Equipped.appendChild(el("div", "g2-empty", "장비 정보를 불러오는 중입니다."));
      return;
    }
    if (eq.length === 0) {
      g2Equipped.appendChild(el("div", "g2-empty", "입은 무기·방어구·장신구가 없습니다."));
    }
    for (const slot of eq) {
      const item = slot.item || null;
      const selected = resolved && resolved.kind === "equipped" && resolved.entry === slot;
      appendG2Row(g2Equipped, {
        slotLabel: slot.slotLabel,
        name: item ? item.name : slot.displayName,
        nameClass: item ? rarityClass(item.rarity) : "",
        sub: item ? slot.displayName : "",
        tags: itemTags(item, Boolean(slot.tracked), slot.requirementMet),
        selected,
        onClick: () => {
          if (selected) return;
          g2Selected = { source: "equipped", slotIndex: slot.slotIndex };
          g2AwaitCreated = null;
          clearCraftSelection();
          g2CraftHighlight = null;
          renderG2(true);
        },
      });
    }

    if (bag.length === 0) {
      g2Bag.appendChild(el("div", "g2-empty", g && g.crafting
        ? "가방에 PoE 장비로 쓸 무기·방어구가 없습니다."
        : "감정한 장비가 없습니다. 봉인 토큰을 감정하면 여기에 보입니다."));
    }
    for (const entry of bag) {
      const item = entry.item || null;
      const tracked = entry.tracked !== false;
      const selected = resolved && resolved.kind === "bag" && resolved.entry === entry;
      const tags = itemTags(item, tracked, item && tracked ? requirementsMet(item.requirements) : true);
      if (entry.equipped) tags.unshift({ text: "착용 중", cls: "is-faint" });
      if (!tracked && Number(entry.count) > 1) tags.push({ text: `×${fmt(entry.count)}`, cls: "is-faint" });
      appendG2Row(g2Bag, {
        name: tracked && item ? item.name : entry.displayName,
        nameClass: item ? rarityClass(item.rarity) : "",
        sub: entry.displayName,
        tags,
        selected,
        onClick: () => {
          if (selected) return;
          g2Selected = { source: "bag", baseFormId: entry.baseFormId, uniqueId: entry.uniqueId };
          g2AwaitCreated = null;
          clearCraftSelection();
          g2CraftHighlight = null;
          renderG2(true);
        },
      });
    }
  }

  function localStatRows(local) {
    if (!local) return [];
    const rows = [];
    const range = (min, max) => `${fmt(min)}–${fmt(max)}`;
    if (Number(local.weaponAttackRate) > 0) {
      rows.push(["물리 피해", range(local.weaponPhysMin, local.weaponPhysMax)]);
      for (const [label, min, max] of [
        ["화염 피해", local.localFlatFireMin, local.localFlatFireMax],
        ["냉기 피해", local.localFlatColdMin, local.localFlatColdMax],
        ["번개 피해", local.localFlatLightningMin, local.localFlatLightningMax],
      ]) {
        if (Number(max) > 0) rows.push([label, range(min, max)]);
      }
      rows.push(["치명타 확률", `${fmt(local.weaponCritChance, 2)}%`]);
      rows.push(["초당 공격", fmt(local.weaponAttackRate, 2)]);
      if (Number(local.weaponDamageMult) > 0) rows.push(["기본 공격 피해", `×${fmt(local.weaponDamageMult, 2)}`]);
    }
    if (Number(local.critDamageBonusPct) > 0) rows.push(["치명타 피해 보너스", `+${fmt(local.critDamageBonusPct, 2)}%`]);
    if (Number(local.armour) > 0) rows.push(["방어도", fmt(local.armour)]);
    if (Number(local.evasion) > 0) rows.push(["회피", fmt(local.evasion)]);
    if (Number(local.energyShield) > 0) rows.push(["에너지 실드", fmt(local.energyShield)]);
    if (Number(local.blockChance) > 0) rows.push(["막기 확률", `${fmt(local.blockChance)}%`]);
    return rows;
  }

  function craftLineChanges(lines, before) {
    const rows = lines.map((line) => ({ line, change: "is-craft-changed" }));
    const remaining = before.slice();
    const key = (line) => line.affixId || "";
    // 같은 문장을 먼저 짝짓고, 남은 줄은 같은 ID끼리(고정 속성처럼 ID가 없는 줄도) 순서대로 짝짓는다.
    for (const row of rows) {
      const index = remaining.findIndex((line) => key(line) === key(row.line) && lineText(line) === lineText(row.line));
      if (index < 0) continue;
      remaining.splice(index, 1);
      row.change = "";
    }
    for (const row of rows) {
      if (!row.change) continue;
      const index = remaining.findIndex((line) => key(line) === key(row.line));
      if (index >= 0) remaining.splice(index, 1);
    }
    return rows.concat(remaining.map((line) => ({ line, change: "is-craft-removed" })));
  }

  function appendLines(card, label, lines, isAffix, before) {
    const current = Array.isArray(lines) ? lines : [];
    const rows = Array.isArray(before) ? craftLineChanges(current, before) : current.map((line) => ({ line, change: "" }));
    if (rows.length === 0) return false;
    card.appendChild(el("div", "g2-section-label", label));
    const list = el("div", "g2-lines");
    for (const { line, change } of rows) {
      const row = el("div", "g2-line");
      if (change) row.classList.add(change);
      if (isAffix) {
        row.appendChild(el("span", `g2-line-kind ${line.type === "prefix" ? "is-prefix" : "is-suffix"}`,
          line.type === "prefix" ? "접두" : "접미"));
      }
      row.appendChild(el("span", "g2-line-text", lineText(line) || "알 수 없는 속성"));
      // 효과가 없다고 단정할 수 있을 때만 표시한다: 고정 속성의 rollable은 '계산에 들어감'과 같고,
      // 어픽스는 팩에서 사라져 문장이 없는 경우(text가 null)만 확실히 효과가 없다.
      const unapplied = isAffix ? !line.text && !line.textKo : line.rollable === false;
      if (unapplied) {
        const note = el("span", "g2-line-note", "효과 미적용");
        note.title = "이 속성은 아직 능력치 계산에 들어가지 않습니다.";
        row.appendChild(note);
      }
      list.appendChild(row);
    }
    card.appendChild(list);
    return true;
  }

  function renderG2Item(g, resolved) {
    g2Item.textContent = "";
    if (!g) {
      g2ItemTag.textContent = "";
      g2Item.appendChild(el("div", "g2-empty", "장비 정보를 불러오는 중입니다."));
      return;
    }
    if (!resolved) {
      g2ItemTag.textContent = "";
      g2Item.appendChild(el("div", "g2-empty", "보여 줄 장비가 없습니다. 장비를 입거나 봉인 토큰을 감정하면 수치를 볼 수 있습니다."));
      return;
    }
    const entry = resolved.entry;
    const item = entry.item || null;
    const tracked = resolved.kind === "bag" ? entry.tracked !== false : Boolean(entry.tracked);
    g2ItemTag.textContent = resolved.kind === "equipped" ? `착용 · ${entry.slotLabel}` : (entry.equipped ? "가방 · 착용 중" : "가방");

    const head = el("div", "g2-item-head");
    head.appendChild(el("div", `g2-item-name ${item ? rarityClass(item.rarity) : ""}`, item ? item.name : entry.displayName));
    if (item) head.appendChild(el("div", "g2-item-skyrim", entry.displayName));
    const meta = el("div", "g2-item-meta");
    if (item) {
      meta.appendChild(el("span", rarityClass(item.rarity), tracked ? (RARITY_LABEL[item.rarity] || "일반") : "감정 전"));
      meta.appendChild(el("span", "", `아이템 레벨 ${fmt(item.itemLevel)}`));
    }
    if (meta.childNodes.length > 0) head.appendChild(meta);
    g2Item.appendChild(head);

    if (!item) {
      g2Item.appendChild(el("p", "g2-note", "감정하지 않은 장신구에는 PoE 수치가 붙지 않습니다. 봉인 토큰을 감정해 얻은 반지·목걸이만 수치가 있습니다."));
      return;
    }
    if (!tracked) {
      g2Item.appendChild(el("p", "g2-note",
        `감정하지 않은 스카이림 장비입니다. 레벨 ${fmt(item.itemLevel)}에 맞춘 기본 수치만 적용되고, 어픽스와 요구치는 없습니다.`));
    }
    if (resolved.kind === "equipped" && entry.requirementMet === false) {
      g2Item.appendChild(el("p", "g2-warn", "요구치를 채우지 못해 이 장비의 PoE 수치가 적용되지 않고 있습니다."));
    }

    const statRows = localStatRows(item.local);
    g2Item.appendChild(el("div", "g2-section-label", "장비 수치"));
    if (statRows.length === 0) {
      g2Item.appendChild(el("div", "g2-empty-inline", "방어·무기 수치가 없는 장비입니다."));
    } else {
      const kv = el("div", "sk2-kv g2-kv");
      for (const [k, v] of statRows) {
        kv.appendChild(el("span", "sk2-kv-k", k));
        kv.appendChild(el("span", "sk2-kv-v", v));
      }
      g2Item.appendChild(kv);
    }

    const parts = requirementParts(item.requirements);
    g2Item.appendChild(el("div", "g2-section-label", "요구치"));
    if (parts.length === 0) {
      g2Item.appendChild(el("div", "g2-empty-inline", "요구치 없음"));
    } else {
      const reqRow = el("div", "g2-reqs");
      for (const p of parts) {
        const chip = el("span", `g2-req ${p.met ? "is-met" : "is-unmet"}`);
        chip.appendChild(el("span", "g2-req-k", p.label));
        chip.appendChild(el("span", "g2-req-v", fmt(p.need)));
        if (!p.met) chip.title = `현재 ${fmt(p.have)}`;
        reqRow.appendChild(chip);
      }
      g2Item.appendChild(reqRow);
    }

    const highlight = g2CraftHighlight;
    const before = highlight && highlight.kind === "item" && sameTarget(highlight.target, itemTargetOf(resolved))
      ? highlight.before : null;
    appendLines(g2Item, "고정 속성", item.implicit, false, before && (before.implicit || []));
    if (tracked) {
      if (!appendLines(g2Item, "어픽스", item.affixes, true, before && (before.affixes || []))) {
        g2Item.appendChild(el("div", "g2-section-label", "어픽스"));
        g2Item.appendChild(el("div", "g2-empty-inline", "어픽스 없음"));
      }
    }
  }

  function renderG2Tokens(g) {
    g2Tokens.textContent = "";
    if (!g) {
      g2Wisdom.textContent = "";
      return;
    }
    const wisdom = Math.max(0, Number(g.wisdomCount) || 0);
    g2Wisdom.textContent = `감정 주문서 ${wisdom}개`;
    g2Wisdom.classList.toggle("is-empty", wisdom <= 0);
    const tokens = g.tokens || [];
    if (tokens.length === 0) {
      g2Tokens.appendChild(el("div", "g2-empty", "감정할 토큰이나 주얼이 없습니다. 몬스터를 처치하면 떨어집니다."));
      return;
    }
    for (const tk of tokens) {
      const key = tokenKey(tk);
      const row = el("div", "g2-token");
      const main = el("div", "g2-token-main");
      const body = el("span", "g2-row-body");
      body.appendChild(el("span", `g2-row-name ${rarityClass(tk.rarity)}`, tk.displayName || "봉인 토큰"));
      const subParts = [tk.slotLabel, tk.jewelFormId || tk.isUniqueToken ? "" : `T${tk.tier}`].filter(Boolean);
      body.appendChild(el("span", "g2-row-sub", subParts.join(" · ")));
      main.appendChild(body);
      main.appendChild(el("span", "g2-token-count", `×${fmt(tk.count)}`));
      const pendingHere = Boolean(g2InFlight && g2InFlight.key === key);
      const btn = el("button", "g2-btn", pendingHere ? "감정 중…" : "감정");
      btn.type = "button";
      // 감정 하나가 끝나기 전에는 모든 감정 버튼을 잠근다(같은 주문서·토큰을 두 번 쓰는 입력 방지).
      btn.disabled = !tk.canIdentify || Boolean(g2InFlight);
      btn.onclick = () => {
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
              renderG2(true);
            }
          }, G2_REQUEST_TIMEOUT_MS),
        };
        renderG2(true);
        window.poeSendCommand(tk.jewelFormId ? { op, reqId, baseFormId: tk.jewelFormId } : tk.isUniqueToken ? { op, reqId } : {
          op,
          reqId,
          tier: tk.tier,
          rarityCode: tk.rarityCode,
          slotGroup: tk.slotGroup,
        });
      };
      main.appendChild(btn);
      row.appendChild(main);
      if (g2TokenError && g2TokenError.key === key) {
        row.appendChild(el("div", "g2-token-error", g2TokenError.message));
      } else if (!tk.canIdentify && tk.disabledReason) {
        row.appendChild(el("div", "g2-token-reason", tk.disabledReason));
      }
      g2Tokens.appendChild(row);
    }
  }

  // ---- 화폐·쥬얼러 ----
  const G2_CRAFT_OPS = { item: "gearApplyGen1Currency", gem: "gearApplyGen1Jeweller" };

  function clearCraftSelection() {
    if (g2CraftState) clearTimeout(g2CraftState.timer);
    g2CraftState = null;
  }

  function itemTargetOf(resolved) {
    // PoE 수치가 없는 미감정 장신구는 화폐 대상이 아니다.
    if (!resolved || !resolved.entry.item || !Number(resolved.entry.baseFormId)) return null;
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
      renderG2(true);
    }, G2_REQUEST_TIMEOUT_MS);
  }

  function sendCraft(kind, currencyId, target, preview, before) {
    const reqId = window.poeNextReqId();
    const op = G2_CRAFT_OPS[kind];
    if (kind === "item") g2AwaitCreated = null;
    waitForCraft({ kind, currencyId, target, op, reqId, phase: preview ? "preview" : "applying", before });
    const cmd = kind === "item"
      ? { op, reqId, preview, currencyId, baseFormId: target.baseFormId, uniqueId: target.uniqueId, preferEquipped: target.preferEquipped }
      : { op, reqId, preview, currencyId, slotIndex: target.slotIndex, bagUniqueId: target.bagUniqueId };
    if (kind === "item" && target.preferEquipped) cmd.slotIndex = target.slotIndex;
    renderG2(true);
    window.poeSendCommand(cmd);
  }

  function refreshCraftAfterUse() {
    const st = g2CraftState;
    const g = g2Data();
    if (craftPendingPhase(st) !== "refresh" || !g || !g.crafting) return;

    if (st.created) {
      // 성공 알림 다음에 오는 패널 자료에서 실제 기록을 찾는다. 없으면 이후 자료를 기다린다.
      const { baseFormId, uniqueId } = st.created;
      const entries = st.target.preferEquipped ? g.equippedSlots : g.bagItems;
      const entry = (entries || []).find((e) => e.baseFormId === baseFormId && e.uniqueId === uniqueId &&
        (!st.target.preferEquipped || e.slotIndex === st.target.slotIndex));
      if (!entry) return;
      if (!st.target.preferEquipped) g2Selected = { source: "bag", baseFormId, uniqueId };
    }
    const target = st.kind === "item" ? itemTargetOf(resolveG2Selection(g)) : gemTargetOf(resolveGemSelection(g));
    if (g2CraftState !== st) return;
    const expected = st.created ? { ...st.target, ...st.created } : st.target;
    if (!sameTarget(target, expected)) {
      clearCraftSelection();
      return;
    }
    g2CraftHighlight = { kind: st.kind, target, before: st.before };
    sendCraft(st.kind, st.currencyId, target, true);
  }

  function appendCurrencyButtons(grid, list, kind, target) {
    grid.textContent = "";
    const busy = isCraftUsePhase(g2CraftState?.phase);
    for (const cur of list) {
      const count = Math.max(0, Number(cur.count) || 0);
      const btn = el("button", "g2-cur");
      btn.type = "button";
      const selected = g2CraftState && g2CraftState.kind === kind && g2CraftState.currencyId === cur.id &&
        (sameTarget(g2CraftState.target, target) || craftPendingPhase(g2CraftState) === "refresh");
      if (selected) btn.classList.add("is-selected");
      btn.setAttribute("aria-pressed", Boolean(selected));
      btn.appendChild(el("span", "g2-cur-name", cur.name));
      btn.appendChild(el("span", "g2-cur-count", `×${fmt(count)}`));
      btn.disabled = !target || count <= 0 || Boolean(busy);
      btn.title = count <= 0 ? `${cur.name}이(가) 없습니다.` : (!target ? "먼저 대상을 고르세요." : "");
      btn.onclick = () => {
        if (btn.disabled) return;
        sendCraft(kind, cur.id, target, true);
      };
      grid.appendChild(btn);
    }
  }

  function renderCraftResult(list, target, before) {
    const st = g2CraftState;
    const cur = st && list.find((c) => c.id === st.currencyId);
    const empty = st && !(cur && Number(cur.count) > 0);
    const busy = isCraftUsePhase(st?.phase);
    const ready = st && st.phase === "ready" && !empty && sameTarget(st.target, target);
    let message = target ? "오브를 고르세요." : "먼저 대상을 고르세요.";
    if (st) {
      if (st.phase === "applying") message = "사용하는 중…";
      else if (st.phase === "refresh") message = "사용 결과를 확인하는 중…";
      else if (empty) message = `${cur ? cur.name : "선택한 오브"} 0개`;
      else if (st.phase === "preview") message = "쓸 수 있는지 확인하는 중…";
      else message = st.message || (ready ? "쓸 수 있습니다." : "쓸 수 없습니다.");
    }
    if (g2CraftMessage.textContent !== message) g2CraftMessage.textContent = message;
    g2CraftResult.classList.toggle("is-ok", Boolean(ready));
    g2CraftResult.classList.toggle("is-err", Boolean(st && !busy && (empty || st.phase === "refused")));
    g2CraftUse.disabled = !ready;
    g2CraftUse.onclick = () => {
      if (g2CraftUse.disabled) return;
      g2CraftHighlight = null;
      sendCraft(st.kind, st.currencyId, st.target, false, before);
    };
    g2CraftCancel.disabled = !st || st.phase === "applying";
  }

  function renderG2Craft(g, resolved, gem) {
    if (!g2Craft) return;
    const on = Boolean(g && g.crafting);
    g2Craft.classList.toggle("hidden", !on);
    if (g2LockedText) {
      g2LockedText.textContent = on
        ? "호신부, 두 번째 반지·허리띠 칸은 다음 업데이트에서 열립니다."
        : "화폐 오브 제작, 호신부, 두 번째 반지·허리띠 칸은 다음 업데이트에서 열립니다. 지금은 봉인 토큰을 감정하고, 입은 장비의 PoE 수치를 확인할 수 있습니다.";
    }
    if (!on) return;

    const gemMode = g2CraftMode === "gem";
    g2ModeItem.classList.toggle("is-selected", !gemMode);
    g2ModeGem.classList.toggle("is-selected", gemMode);
    g2ModeItem.setAttribute("aria-pressed", !gemMode);
    g2ModeGem.setAttribute("aria-pressed", gemMode);
    g2Currency.classList.toggle("is-inactive", gemMode);
    g2GemMode.classList.toggle("is-inactive", !gemMode);

    const itemTarget = itemTargetOf(resolved);
    const gemTarget = gemTargetOf(gem);
    if (gemMode) {
      g2CraftTarget.textContent = gem ? `${gem.name || gem.gemId} · 보조 소켓 ${fmt(gem.socketCount)}/${fmt(g.maxGemSockets || 5)}`
        : "스킬 칸이나 가방에 젬이 없습니다";
    } else if (itemTarget) {
      const e = resolved.entry;
      g2CraftTarget.textContent = e.tracked === false ? e.displayName : e.item.name;
    } else {
      g2CraftTarget.textContent = resolved ? "감정하지 않은 장신구에는 쓸 수 없습니다" : "왼쪽에서 장비를 고르세요";
    }
    g2CraftTarget.title = g2CraftTarget.textContent;

    const currencies = (g.currencies || []).slice().sort((a, b) => (Number(a.dropLevel) - Number(b.dropLevel)) || String(a.name).localeCompare(String(b.name)));
    appendCurrencyButtons(g2Currency, currencies, "item", itemTarget);
    if (!currencies.length) {
      g2Currency.appendChild(el("div", "g2-empty-inline", "쓸 수 있는 화폐가 없습니다."));
    }

    g2GemList.textContent = "";
    const gemTargets = gemTargetsOf(g);
    if (gemTargets.length === 0) {
      g2GemList.appendChild(el("div", "g2-empty", "스킬 칸이나 가방에 젬이 없습니다."));
    }
    for (const t of gemTargets) {
      const highlight = g2CraftHighlight;
      const changed = highlight && highlight.kind === "gem" && sameTarget(highlight.target, gemTargetOf(t)) &&
        highlight.before !== t.socketCount;
      appendG2Row(g2GemList, {
        slotLabel: t.kind === "slot" ? `칸 ${t.slotIndex + 1}` : "가방",
        name: t.name || t.gemId,
        sub: `Lv.${fmt(t.level)}`,
        tags: [{ text: changed ? `소켓 ${fmt(highlight.before)} → ${fmt(t.socketCount)}` : `소켓 ${fmt(t.socketCount)}`,
          cls: changed ? "is-craft-changed" : "is-faint" }],
        selected: gem === t,
        onClick: () => {
          if (gem === t) return;
          g2GemSelected = gemTargetOf(t);
          clearCraftSelection();
          g2CraftHighlight = null;
          renderG2(true);
        },
      });
    }
    const jewellers = (g.jewellers || []).slice().sort((a, b) => Number(a.targetSockets) - Number(b.targetSockets));
    appendCurrencyButtons(g2Jeweller, jewellers, "gem", gemTarget);
    renderCraftResult(gemMode ? jewellers : currencies, gemMode ? gemTarget : itemTarget,
      gemMode ? gem?.socketCount : resolved?.entry.item);
  }

  for (const [mode, button] of [["item", g2ModeItem], ["gem", g2ModeGem]]) {
    button.onclick = () => {
      if (g2CraftMode === mode) return;
      g2CraftMode = mode;
      clearCraftSelection();
      g2OrbModes.scrollTop = 0;
      renderG2(true);
    };
  }
  g2CraftCancel.onclick = () => {
    clearCraftSelection();
    renderG2(true);
  };

  // ---- 반지2·허리띠·호신부(P5-4, 계획 12.4 E7) ----
  // 자료: gen1Gear.virtual { ring2, belt, ring2Candidates, beltCandidates }, gen1Gear.charms { unlockedSlots, slots[3], bag[] }.
  // 명령은 게임이 한 직렬 거래로 처리하고 알림(op·reqId)으로 답한다. 거절은 그 영역 아래에 붙이고, 성공은 알림을 둔다.
  const G2_SLOT_OPS = new Set(["gearEquipRing2", "gearUnequipRing2", "gearEquipBelt", "gearUnequipBelt",
    "gearEquipGen1Charm", "gearUnequipGen1Charm"]);
  let g2SlotRequest = null; // { op, reqId, area: "virtual"|"charm", timer }
  let g2SlotError = null;   // { area, message }
  let g2VirtualOpen = null; // "ring2" | "belt" | null — 후보 목록을 펼친 칸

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
          renderG2(true);
        }
      }, G2_REQUEST_TIMEOUT_MS),
    };
    renderG2(true);
    window.poeSendCommand({ ...cmd, reqId });
  }

  function renderSlotError(box, area) {
    const message = g2SlotError && g2SlotError.area === area ? g2SlotError.message : "";
    box.textContent = "";
    box.classList.toggle("hidden", !message);
    box.classList.toggle("is-err", Boolean(message));
    if (message) box.appendChild(el("span", "g2-craft-msg", message));
  }

  function slotButton(label, disabled, onClick) {
    const btn = el("button", "g2-btn", label);
    btn.type = "button";
    btn.disabled = disabled;
    btn.onclick = () => { if (!btn.disabled) onClick(); };
    return btn;
  }

  function renderVirtualSlots(v) {
    g2Virtual.textContent = "";
    const busy = Boolean(g2SlotRequest);
    const defs = [
      { key: "ring2", label: "반지 2", slot: v.ring2, candidates: v.ring2Candidates || [], equipOp: "gearEquipRing2",
        unequipOp: "gearUnequipRing2", empty: "감정한 반지가 가방에 없습니다. 봉인된 장신구 토큰을 감정하세요." },
      { key: "belt", label: "허리띠", slot: v.belt, candidates: v.beltCandidates || [], equipOp: "gearEquipBelt",
        unequipOp: "gearUnequipBelt", empty: "감정한 허리띠가 가방에 없습니다. 봉인된 벨트 토큰(토큰 목록의 '벨트')을 감정하세요." },
    ];
    for (const d of defs) {
      if (d.key === "ring2" && v.engineRing2) continue;
      const occupied = Boolean(d.slot && d.slot.occupied);
      const item = occupied ? d.slot.item : null;
      const row = el("div", "g2-slot-row");
      row.appendChild(el("span", "g2-row-slot", d.label));
      const body = el("span", "g2-row-body");
      body.appendChild(el("span", `g2-row-name ${item ? rarityClass(item.rarity) : ""}`,
        item ? item.name : (occupied ? "알 수 없는 장비" : "비어 있음")));
      if (item && Array.isArray(item.implicit) && item.implicit.length > 0) {
        body.appendChild(el("span", "g2-row-sub", item.implicit.map(lineText).join(" · ")));
      }
      row.appendChild(body);
      const actions = el("span", "g2-slot-actions");
      const open = g2VirtualOpen === d.key;
      actions.appendChild(slotButton(open ? "닫기" : (occupied ? "바꾸기" : "장착"), busy, () => {
        g2VirtualOpen = open ? null : d.key;
        renderG2(true);
      }));
      if (occupied) {
        actions.appendChild(slotButton("해제", busy, () => sendSlotCommand("virtual", { op: d.unequipOp })));
      }
      row.appendChild(actions);
      g2Virtual.appendChild(row);
      if (!open) continue;
      const list = el("div", "g2-slot-candidates");
      const candidates = d.candidates.filter((c) => !(occupied && c.baseFormId === d.slot.baseFormId && c.uniqueId === d.slot.uniqueId));
      if (candidates.length === 0) list.appendChild(el("div", "g2-empty-inline", d.empty));
      for (const c of candidates) {
        const cr = el("div", "g2-slot-row");
        const cb = el("span", "g2-row-body");
        cb.appendChild(el("span", `g2-row-name ${c.item ? rarityClass(c.item.rarity) : ""}`, c.item ? c.item.name : c.displayName));
        // 스카이림 폼 이름은 PoE 이름과 다를 때만 덧붙인다.
        if (c.item && c.displayName && c.displayName !== c.item.name) cb.appendChild(el("span", "g2-row-sub", c.displayName));
        cr.appendChild(cb);
        const met = c.item ? requirementsMet(c.item.requirements) : true;
        const btn = slotButton("장착", busy, () => {
          g2VirtualOpen = null;
          sendSlotCommand("virtual", { op: d.equipOp, baseFormId: c.baseFormId, uniqueId: c.uniqueId });
        });
        if (!met) btn.title = "요구치를 채우지 못하면 장착해도 PoE 수치(허리띠는 호신부 칸)가 적용되지 않습니다.";
        cr.appendChild(btn);
        list.appendChild(cr);
      }
      g2Virtual.appendChild(list);
    }
    renderSlotError(g2VirtualError, "virtual");
  }

  function renderCharms(c) {
    g2CharmSlots.textContent = "";
    g2CharmBag.textContent = "";
    const busy = Boolean(g2SlotRequest);
    const unlocked = Math.max(0, Number(c.unlockedSlots) || 0);
    const slots = Array.isArray(c.slots) ? c.slots : [];
    g2CharmOpen.textContent = `열린 칸 ${unlocked}/${slots.length || 3}`;
    let freeSlot = -1;
    slots.forEach((s, i) => {
      const locked = i >= unlocked;
      const row = el("div", `g2-slot-row ${locked ? "is-locked" : ""}`);
      row.appendChild(el("span", "g2-row-slot", `칸 ${i + 1}`));
      const body = el("span", "g2-row-body");
      if (!s.charmId) {
        body.appendChild(el("span", "g2-row-name", locked ? "잠김" : "비어 있음"));
        body.appendChild(el("span", "g2-row-sub", locked ? "호신부 칸이 있는 허리띠를 차면 열립니다." : "아래 가방의 호신부를 장착하세요."));
        if (!locked && freeSlot < 0) freeSlot = i;
      } else {
        body.appendChild(el("span", "g2-row-name", s.name));
        body.appendChild(el("span", "g2-row-sub", `${s.triggerText} · ${s.effectText} ${fmt(s.durationSec, 1)}초`));
        const bar = el("span", "g2-charge-bar");
        const active = Number(s.remainingSec) > 0;
        const fill = el("span", `g2-charge-fill ${active ? "is-active" : ""}`);
        const max = Math.max(1, Number(s.chargesMax) || 1);
        fill.style.width = `${Math.min(100, (Math.max(0, Number(s.charges) || 0) / max) * 100)}%`;
        bar.appendChild(fill);
        body.appendChild(bar);
      }
      row.appendChild(body);
      const tags = el("span", "g2-row-tags");
      if (s.charmId) {
        const active = Number(s.remainingSec) > 0;
        tags.appendChild(el("span", `g2-tag ${active ? "is-active" : "is-faint"}`,
          active ? `발동 중 ${fmt(s.remainingSec, 1)}초` : `충전 ${fmt(s.charges)}/${fmt(s.chargesMax)} (사용 ${fmt(s.chargesUsed, 2)})`));
      }
      row.appendChild(tags);
      if (s.charmId) {
        row.appendChild(slotButton("해제", busy, () => sendSlotCommand("charm", { op: "gearUnequipGen1Charm", slotIndex: i })));
      }
      g2CharmSlots.appendChild(row);
    });
    const bag = Array.isArray(c.bag) ? c.bag : [];
    if (bag.length === 0) {
      g2CharmBag.appendChild(el("div", "g2-empty", "가방에 호신부가 없습니다. 마법 이상 몬스터를 처치하면 떨어집니다."));
    }
    for (const b of bag) {
      const row = el("div", "g2-slot-row");
      const body = el("span", "g2-row-body");
      body.appendChild(el("span", "g2-row-name", `${b.name} ×${fmt(b.count)}`));
      body.appendChild(el("span", "g2-row-sub", `${b.triggerText} · ${b.effectText}`));
      row.appendChild(body);
      const btn = slotButton("장착", busy || freeSlot < 0, () =>
        sendSlotCommand("charm", { op: "gearEquipGen1Charm", slotIndex: freeSlot, charmId: b.charmId }));
      btn.title = freeSlot < 0 ? (unlocked === 0 ? "호신부 칸이 있는 허리띠를 먼저 차세요." : "빈 호신부 칸이 없습니다. 먼저 하나를 해제하세요.")
        : "새로 장착한 호신부는 충전 0에서 시작합니다.";
      row.appendChild(btn);
      g2CharmBag.appendChild(row);
    }
    renderSlotError(g2CharmError, "charm");
  }

  function renderG2Slots(g) {
    if (!g2SlotsRoot) return;
    const f = (lastData && lastData.contentFeatures) || {};
    const show = Boolean(g && g.virtual && g.charms && f.virtualSlots && f.charms);
    g2SlotsRoot.classList.toggle("hidden", !show);
    if (g2Locked) g2Locked.classList.toggle("hidden", Boolean(show && g && g.crafting));
    if (!show) return;
    renderVirtualSlots(g.virtual);
    renderCharms(g.charms);
  }

  function renderG2Stats() {
    g2Stats.textContent = "";
    const s = lastData && lastData.stats;
    if (!s) {
      g2Stats.appendChild(el("span", "sk2-kv-k", "능력치를 불러오는 중입니다."));
      return;
    }
    const rows = [
      ["힘 / 민첩 / 지능", `${s.str ?? 0} / ${s.dex ?? 0} / ${s.intel ?? 0}`],
      ["생명력 / 마나", `${s.poeMaxLife ?? 0} / ${s.poeMaxMana ?? 0}`],
      ...(s.stunThreshold != null ? [["기절 한계치", s.stunThreshold], ["물리 가시 피해", s.physicalThorns]] : []),
      ["에너지 실드", `${s.esCurrent ?? 0} / ${s.esMax ?? 0}`],
      ["방어도 / 회피", `${s.armour ?? 0} / ${s.evasion ?? 0}`],
      ["공격 막기", `${s.attackBlock ?? 0}%`],
      ["화염 / 냉기 저항", `${s.fireResist ?? 0}% / ${s.coldResist ?? 0}%`],
      ["번개 / 카오스 저항", `${s.lightningResist ?? 0}% / ${s.chaosResist ?? 0}%`],
    ];
    for (const [k, v] of rows) {
      g2Stats.appendChild(el("span", "sk2-kv-k", k));
      g2Stats.appendChild(el("span", "sk2-kv-v", v));
    }
  }

  function g2SignatureOf(g) {
    const s = (lastData && lastData.stats) || null;
    return JSON.stringify([
      g, s && [s.str, s.dex, s.intel, s.poeMaxLife, s.poeMaxMana, s.stunThreshold, s.physicalThorns, s.esCurrent, s.esMax, s.armour, s.evasion,
        s.attackBlock, s.fireResist, s.coldResist, s.lightningResist, s.chaosResist],
      lastData && lastData.exileLevel, g2Selected, g2TokenError, g2InFlight && g2InFlight.key,
      g2GemSelected, g2CraftMode, g2CraftState && [g2CraftState.kind, g2CraftState.currencyId, g2CraftState.target, g2CraftState.phase,
        g2CraftState.message],
      g2SlotRequest && g2SlotRequest.reqId, g2SlotError, g2VirtualOpen, lastData && lastData.contentFeatures,
    ]);
  }

  function positionG2Toast() {
    // 알림의 세로 위치는 좌우 배치와 같으므로 세로 범위만 비교한다(가로까지 보면 옮긴 뒤 다시 돌아오는 왕복이 생긴다).
    const toast = g2PanelToast.getBoundingClientRect();
    const result = g2CraftResult.getBoundingClientRect();
    const overlapsResult = !g2PanelToast.classList.contains("hidden") && !g2Craft.classList.contains("hidden") &&
      result.height > 0 && toast.top < result.bottom && toast.bottom > result.top;
    g2Shell.classList.toggle("is-gear-toast-left", overlapsResult);
  }
  window.addEventListener("resize", positionG2Toast);

  function renderG2(force) {
    if (!g2Root || !lastData) return;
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
    const signature = g2SignatureOf(g);
    if (!force && signature === g2LastSignature) return;
    g2LastSignature = signature;
    const scrollTops = g2Scrolls.map((node) => node.scrollTop);
    renderG2Lists(g, resolved);
    renderG2Item(g, resolved);
    renderG2Tokens(g);
    renderG2Stats();
    renderG2Craft(g, resolved, gem);
    renderG2Slots(g);
    g2Scrolls.forEach((node, i) => { node.scrollTop = scrollTops[i]; });
    positionG2Toast();
  }

  function clearG2InFlight() {
    if (g2InFlight && g2InFlight.timer) clearTimeout(g2InFlight.timer);
    g2InFlight = null;
  }

  function resetG2State() {
    g2Selected = null;
    g2TokenError = null;
    clearG2InFlight();
    clearCraftSelection();
    g2CraftMode = "item";
    g2CraftHighlight = null;
    g2GemSelected = null;
    clearSlotRequest();
    g2SlotError = null;
    g2VirtualOpen = null;
    g2AwaitCreated = null;
    g2LastSignature = "";
  }

  function renderAll() {
    if (!lastData) return;
    // 화폐 제작이 꺼진 패키지는 장착 장비·감정 화면(tab-panel-gear2)을 그린다. 아래 제작 화면은 그대로.
    if (isGen1View(lastData)) {
      renderG2(false);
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

  window.poeGearModule = {
    isGen1View,
    // 미리 보기 응답은 떠 있는 사용 성공 알림을 바꾸지 않는다. 취소한 요청의 응답도 여기서 거둔다.
    onCraftPreviewReply(ok, message, detail) {
      const st = g2CraftState;
      if (craftPendingPhase(st) === "preview" && detail.op === st.op && Number(detail.reqId) === st.reqId) {
        clearTimeout(st.timer);
        g2CraftState = { ...st, phase: ok ? "ready" : "refused", timedOutPhase: null, message, timer: 0 };
        renderG2(true);
        return true;
      }
      return detail.preview === true && (detail.op === G2_CRAFT_OPS.item || detail.op === G2_CRAFT_OPS.gem);
    },
    // 서버 명령 응답 알림(detail에 op·reqId·생성 장비 식별자). 진행 중인 감정 요청과 op·reqId가 같을 때만
    // 그 토큰 행에 붙인다. 감정 거절을 행에 붙였으면 true(떠 있는 알림은 app.js가 거둔다).
    onServerToast(ok, message, detail) {
      positionG2Toast();
      const d = detail || {};
      const st = g2CraftState;
      if (craftPendingPhase(st) === "applying" && d.op === st.op && Number(d.reqId) === st.reqId) {
        if (ok) {
          const baseFormId = Number(d.createdBaseFormId);
          const uniqueId = Number(d.createdUniqueId);
          const created = st.kind === "item" && baseFormId > 0 && uniqueId > 0 ? { baseFormId, uniqueId } : null;
          waitForCraft({ ...st, phase: "refresh", timedOutPhase: null, created });
          renderG2(true);
          return false;
        }
        clearTimeout(st.timer);
        g2CraftState = { ...st, phase: "refused", timedOutPhase: null, message: message || "쓰지 못했습니다.", timer: 0 };
        renderG2(true);
        return true;
      }
      // 반지2·허리띠·호신부 응답: 거절은 그 영역 아래에 붙이고 떠 있는 알림은 거둔다.
      if (g2SlotRequest && G2_SLOT_OPS.has(d.op) && d.op === g2SlotRequest.op && Number(d.reqId) === g2SlotRequest.reqId) {
        const area = g2SlotRequest.area;
        clearSlotRequest();
        g2SlotError = ok ? null : { area, message: message || "처리하지 못했습니다." };
        renderG2(true);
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
        renderG2(true);
        return false;
      }
      g2AwaitCreated = null;
      g2TokenError = { key: request.key, message: message || "감정하지 못했습니다." };
      renderG2(true);
      return Boolean(g2Tokens && g2Tokens.querySelector(".g2-token-error"));
    },
    // 탭을 옮기면 그 탭의 조작 오류·진행 중 요청·대기 선택을 지운다(결정 308 U5).
    clearTransientErrors() {
      g2TokenError = null;
      clearG2InFlight();
      clearCraftSelection();
      g2CraftHighlight = null;
      clearSlotRequest();
      g2SlotError = null;
      g2VirtualOpen = null;
      g2AwaitCreated = null;
      g2LastSignature = "";
    },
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
      resetG2State();
      selectedRef = null;
      pendingStampBaseFormId = 0;
      prevTrackedBagKeySet.clear();
    },
  };
})();
