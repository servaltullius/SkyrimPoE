(() => {
  "use strict";

  // 상시 HUD와 적 ES 막대(결정 311: Magelight HUD 레이어의 따로 된 뷰). 입력을 받지 않고, 값이 바뀔 때만 DLL이 부른다.
  const hudSpiritChip = document.getElementById("hud-spirit-chip");
  const hudGuardChip = document.getElementById("hud-guard-chip");
  const hudHhChip = document.getElementById("hud-hh-chip");
  const hudChargeChip = document.getElementById("hud-charge-chip");
  const hudInfusionChip = document.getElementById("hud-infusion-chip");
  const hudMapChip = document.getElementById("hud-map-chip");
  const hudBow = document.getElementById("hud-bow");
  const hudCharmsRow = document.getElementById("hud-charms-row");
  const hudEsRow = document.getElementById("hud-es-row");
  const hudEsText = document.getElementById("hud-es-text");
  const hudEsFill = document.getElementById("hud-es-fill");
  const hudLevel = document.getElementById("hud-level");
  const hudXpText = document.getElementById("hud-xp-text");
  const hudXpFill = document.getElementById("hud-xp-fill");
  const hudPtsBadge = document.getElementById("hud-pts-badge");

  function el(tag, cls, text) {
    const node = document.createElement(tag);
    if (cls) node.className = cls;
    if (text !== undefined) node.textContent = text;
    return node;
  }

  // 가진 것만 "이름 개수"로 잇는다. 하나도 없으면 빈 글이다.
  function heldCounts(names, counts) {
    const list = Array.isArray(counts) ? counts : [];
    return names.flatMap((name, i) => (list[i] > 0 ? [`${name} ${list[i]}`] : [])).join(" · ");
  }

  // 결정 283: 화면 세로 1080 기준 배율(패널과 같은 규칙, app.js). 나침반은 화면 세로에 비례하고 ScaleMultiplier를
  // 따르지 않으므로, 적 ES 막대의 높이 위치는 세로 비율로만 정한다(1080p 기준 92px, style.css .enemy-es-root top).
  const BASE_UI_HEIGHT = 1080;
  const BASE_ENEMY_ES_TOP = 92;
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
    const height = Number(window.innerHeight) || BASE_UI_HEIGHT;
    const esTop = Math.round(BASE_ENEMY_ES_TOP * Math.max(1, height / BASE_UI_HEIGHT));
    const key = `${s}|${esTop}`;
    if (key === appliedUiKey) return;
    appliedUiKey = key;
    const hud = document.getElementById("hud-root");
    const enemyEs = document.getElementById("enemy-es-root");
    if (s === 1) {
      for (const node of [hud, enemyEs]) {
        if (!node) continue;
        node.style.transform = "";
        node.style.transformOrigin = "";
      }
      if (hud) { hud.style.left = ""; hud.style.bottom = ""; }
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
    }
    if (enemyEs) enemyEs.style.top = esTop === BASE_ENEMY_ES_TOP ? "" : `${esTop}px`;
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

  window.addEventListener("resize", applyUiScale);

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
      if (hudBow) {
        const shot = h.bowShot;
        hudBow.classList.toggle("hidden", !shot);
        if (shot) {
          hudBow.textContent = "";
          const part = (text, cls) => {
            if (hudBow.childElementCount) hudBow.appendChild(document.createTextNode(" · "));
            const label = document.createElement("span");
            label.textContent = text;
            label.className = cls;
            hudBow.appendChild(label);
          };
          part("활 " + (shot.slot + 1) + "칸", "hud-bow-slot");
          part((shot.primary + shot.extra) + "발", "hud-bow-total");
          if (shot.plannedExtra) part("추가 " + shot.extra + "/" + shot.plannedExtra,
            shot.extra < shot.plannedExtra ? "partial" : "");
          if (shot.pierces) part("관통 " + shot.pierces + "회", "");
          if (shot.hits) part("적중 " + shot.hits + "회", "hud-bow-hits");
        } else hudBow.textContent = "";
      }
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
      if (hudChargeChip) {
        const held = heldCounts(["인내", "격분", "권능"], h.charges);
        hudChargeChip.textContent = held;
        hudChargeChip.classList.toggle("hidden", !held);
      }
      if (hudInfusionChip) {
        const held = heldCounts(["화염", "냉기", "번개", "베리시움"], h.infusions);
        hudInfusionChip.textContent = `주입 ${held}`;
        hudInfusionChip.classList.toggle("hidden", !held);
      }
      if (hudMapChip) {
        if (h.mapActive) {
          const parts = [];
          if (h.mapIsArena4) {
            const st = h.mapFailed ? "결투장 실패" : h.mapBossKilled
              ? (h.mapArena4Unlocked ? "결투장 정복" : "결투장 보스 처치 · 4차 미획득")
              : `4차 결투장 P${Number(h.mapArenaPhase || 1)}`;
            parts.push(st, `Lv.${Number(h.mapAreaLevel || 75)}`);
          } else {
            parts.push(`지도 T${Number(h.mapTier || 1)} Lv.${Number(h.mapAreaLevel || 68)}`);
            if (h.mapFailed) parts.push("지도 실패");
            else if (h.mapBossKilled) parts.push("보스 처치");
            else if (!h.mapExternalDeath) parts.push(h.mapUsesRevives
              ? `부활 ${Number(h.mapRevivesRemaining || 0)}회 남음`
              : `포털 ${Number(h.mapPortalsRemaining || 0)}/${Number(h.mapPortalsTotal || 6)}`);
          }
          if (h.mapExternalDeath) parts.push("사망 처리: 다른 모드");
          hudMapChip.textContent = parts.join(" · ");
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
              ch.occupied ? `${ch.koName} ${ch.charges}/${ch.maxCharges}` : ("charmId" in ch ? "호신부 비어 있음" : "참 비어있음")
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

  applyUiScale();
})();
