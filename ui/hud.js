(() => {
  "use strict";

  // 게임 중 표시(결정 311: Magelight HUD 레이어의 따로 된 뷰, 결정 555). 입력을 받지 않는다.
  // DLL은 값이 바뀔 때만 부르고, 언제 보일지는 여기서 정한다.
  const { render, place, uiScale } = window.poeHudPieces;
  const root = document.getElementById("hud-root");

  const CHARGES = [["endurance", "인내"], ["frenzy", "격분"], ["power", "권능"]];
  const INFUSIONS = [["fire", "화염 주입"], ["cold", "냉기 주입"], ["lightning", "번개 주입"], ["verisium", "베리시움 주입"]];
  const HOLD_MS = { level: 4000, map: 4000, xp: 2000, shot: 2000, shield: 1000 };
  const NAME_MS = 3000;

  let layout = null;     // poeSetHudLayout이 보낸 배치. 오기 전에는 아무것도 그리지 않는다.
  let hud = null;
  let foe = null;
  const nodes = {};      // 조각 id → 화면 요소
  const drawn = {};      // 조각 id → 지금 그려진 글
  const until = {};      // 조각 id → 일이 있은 뒤 보이는 시한
  const namedUntil = {}; // 충전 종류 → 이름을 보이는 시한. 한 번 본 종류는 계속 남는다.
  let timer = 0;

  const ratio = (current, max) => (max > 0 ? (current / max) * 100 : 0);

  function mapText(h) {
    if (!h.mapActive) return null;
    const notes = [];
    if (h.mapFailed) notes.push("실패");
    else if (h.mapBossKilled) notes.push(!h.mapIsArena4 || h.mapArena4Unlocked ? "보스 처치" : "보스 처치, 4차 전직은 아직");
    else {
      notes.push(h.mapIsArena4 ? `보스 ${Number(h.mapArenaPhase || 1)}페이즈` : "보스 남음");
      if (!h.mapExternalDeath) {
        notes.push(h.mapUsesRevives ? `부활 ${Number(h.mapRevivesRemaining || 0)}번`
          : `포털 ${Number(h.mapPortalsRemaining || 0)}/${Number(h.mapPortalsTotal || 0)}`);
      }
    }
    if (h.mapExternalDeath) notes.push("사망 처리는 다른 모드");
    return { title: h.mapIsArena4 ? "4차 결투장" : `지도 ${Number(h.mapTier || 1)}단계`, note: notes.join(", ") };
  }

  function heldCharges(h) {
    const rows = (kinds, counts) => kinds.map(([icon, name], i) => ({ icon, name, count: Number((counts || [])[i] || 0) }));
    return [...rows(CHARGES, h.charges), ...rows(INFUSIONS, h.infusions),
      { icon: "headhunter", name: "헤드헌터", count: Number(h.hhStacks || 0) }];
  }

  function shotValue(shot) {
    return { shots: Number(shot.primary) + Number(shot.extra), hits: Number(shot.hits), pierced: Number(shot.pierces) > 0 };
  }

  // 값이 바뀐 것을 보고 잠깐 보일 시한을 정한다. 불러오기로 바뀐 값은 얻은 것이 아니므로 앞 값이 없는 것으로 본다.
  function noteEvents(next, now) {
    const prev = hud && hud.session === next.session ? hud : null;
    const show = (id) => { until[id] = now + HOLD_MS[id]; };
    if (!prev) for (const id of Object.keys(until)) delete until[id];
    if (prev && next.exileLevel > prev.exileLevel) show("level");
    if (prev && (next.exileXp !== prev.exileXp || next.exileLevel !== prev.exileLevel)) show("xp");
    if (prev && next.bowShot && JSON.stringify(next.bowShot) !== JSON.stringify(prev.bowShot)) show("shot");
    if (prev && prev.esMax > 0 && prev.esCurrent < prev.esMax && next.esCurrent >= next.esMax) show("shield");
    const text = mapText(next);
    const entered = next.mapInCell && !(prev && prev.mapInCell);
    if (text && (entered || JSON.stringify(text) !== JSON.stringify(prev && mapText(prev)))) show("map");
    for (const charge of heldCharges(next)) {
      if (charge.count > 0 && !(charge.icon in namedUntil)) namedUntil[charge.icon] = now + NAME_MS;
    }
  }

  // 조각 id → 보일 값. 보일 것이 없으면 null이다. always는 "늘"로 둔 조각이다.
  const VALUES = {
    charge(always, now) {
      const list = heldCharges(hud).filter((c, i) => c.count > 0 || (always && i < CHARGES.length));
      return list.length ? list.map((c) => ({ ...c, name: now < namedUntil[c.icon] ? c.name : "" })) : null;
    },
    shield(always, now) {
      const { esCurrent: current, esMax: max, guardShield: guard, guardMax } = hud;
      const shield = max > 0 && (always || current < max || now < until.shield) ? ratio(current, max) : null;
      const lava = guardMax > 0 && guard > 0 ? ratio(guard, guardMax) : null;
      return shield === null && lava === null ? null : { shield, guard: lava };
    },
    foe(always) {
      if (!foe || !foe.visible || !(always || foe.fighting)) return null;
      return { name: foe.name || "", rarity: Number(foe.rarity || 0), pct: Number(foe.fillPermille || 0) / 10 };
    },
    charm(always) {
      // 걸려 있는 효과는 칸이 아니라 효과마다 하나다. 칸에서 뺀 호신부의 효과도 끝날 때까지 남는다.
      const active = (hud.charmEffects || []).map((c) => ({ value: c.secondsLeft > 0 ? `${c.secondsLeft}초` : "", text: c.text }));
      const idle = (always && hud.charms ? hud.charms : []).filter((c) => c.occupied && !c.active)
        .map((c) => ({ value: `${c.charges}/${c.maxCharges}`, text: c.koName, idle: true }));
      return active.length || idle.length ? [...active, ...idle] : null;
    },
    level(always, now) {
      if (!always && !(now < until.level)) return null;
      return { level: hud.exileLevel, points: Number(hud.unallocatedPoints || 0), key: (layout.keyLabels || {}).tree || "" };
    },
    map: (always, now) => (always || now < until.map ? mapText(hud) : null),
    xp: (always, now) => (always || now < until.xp ? { level: hud.exileLevel, pct: ratio(hud.exileXp, hud.exileReqXp) } : null),
    shot: (always, now) => (hud.bowShot && (always || now < until.shot) ? shotValue(hud.bowShot) : null),
  };

  // 바뀐 조각만 다시 그리고, 시한이 있으면 그때 한 번 더 그린다.
  function update() {
    clearTimeout(timer);
    if (!layout || !hud) return;
    const now = Date.now();
    const ui = uiScale(layout.uiScale);
    for (const piece of layout.pieces) {
      const id = piece.id;
      const node = nodes[id];
      const value = piece.when === "off" || !VALUES[id] ? null : VALUES[id](piece.when === "on", now);
      const html = value ? render(id, value) : "";
      const key = html && `${html}|${piece.x},${piece.y},${piece.scale},${ui},${window.innerWidth}x${window.innerHeight}`;
      if (drawn[id] === key) continue;
      drawn[id] = key;
      node.innerHTML = html;
      node.classList.toggle("hidden", !html);
      if (html) place(node, piece, ui);
    }
    const next = Math.min(...[...Object.values(until), ...Object.values(namedUntil)].filter((t) => t > now));
    if (Number.isFinite(next)) timer = setTimeout(update, next - now + 10);
  }

  window.poeSetHudLayout = (jsonStr) => {
    layout = JSON.parse(jsonStr);
    for (const { id } of layout.pieces) {
      if (nodes[id]) continue;
      nodes[id] = document.createElement("div");
      nodes[id].className = "hud-piece hidden";
      nodes[id].dataset.piece = id;
      root.appendChild(nodes[id]);
    }
    update();
  };

  // 결정 185: 적의 에너지 실드. visible이 false면 숨긴다. rarity: 0 일반, 1 매직, 2 레어
  window.poeUpdateEnemyEs = (jsonStr) => {
    foe = JSON.parse(jsonStr);
    update();
  };

  window.poeUpdateHud = (jsonStr) => {
    const next = JSON.parse(jsonStr);
    noteEvents(next, Date.now());
    hud = next;
    update();
  };

  window.addEventListener("resize", update);
})();
