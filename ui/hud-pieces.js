(() => {
  "use strict";

  // 게임 중 표시의 조각(결정 555). HUD(hud.js)와 화면 배치(layout.js)가 같은 그림과 자리 계산을 쓴다.
  // 조각의 이름, 설명, 처음 자리는 DLL이 보낸다(plugin/src/core/UserSettings.cpp).

  // 직접 그린 문양(48×48). .f는 채운 모양이다.
  const ICONS = {
    endurance: '<path class="f" d="M24 4l17 10v20L24 44 7 34V14z"/>',
    frenzy: '<path class="f" d="M24 3l7 14 14 7-14 7-7 14-7-14-14-7 14-7z"/>',
    power: '<path class="f" d="M24 12a12 12 0 100 24 12 12 0 000-24z"/><path d="M24 3v4M24 41v4M3 24h4M41 24h4M9 9l3 3M36 36l3 3M39 9l-3 3M12 36l-3 3"/>',
    fire: '<path class="f" d="M25 4c2 9 12 13 12 25a13 13 0 01-26 0c0-7 5-9 6-15 3 2 4 5 4 8 4-4 6-10 4-18z"/>',
    cold: '<path d="M24 5v38M7.5 14.5l33 19M40.5 14.5l-33 19"/><path d="M24 12l-5-5M24 12l5-5M24 36l-5 5M24 36l5 5M14 18l-7 1.5M14 18l-2-7M34 30l7-1.5M34 30l2 7M34 18l7 1.5M34 18l2-7M14 30l-7-1.5M14 30l-2 7"/>',
    lightning: '<path class="f" d="M27 4L12 27h9l-3 17 18-25h-10z"/>',
    verisium: '<path class="f" d="M24 3l11 15-11 27-11-27z"/><path d="M7 22l-3 8 6 7M41 22l3 8-6 7"/>',
    headhunter: '<path class="f" fill-rule="evenodd" d="M9 7c0 21 5 32 15 37 10-5 15-16 15-37-5 4-9 5-15 5S14 11 9 7zM14 21l8 3-6 5zM34 21l-8 3 6 5z"/>',
    ward: '<path class="f" d="M9 6h30v21c0 9-7 14-15 17-8-3-15-8-15-17z"/>',
    charm: '<path d="M16 4c0 6 3 9 8 9s8-3 8-9"/><path class="f" fill-rule="evenodd" d="M24 13l14 15-14 17-14-17zM24 22l-5 6 5 7 5-7z"/>',
  };
  const TONES = {
    endurance: "#f3ab58", frenzy: "#9ddc8c", power: "#c9b6ff",
    fire: "#ff9d72", cold: "#a5d8f3", lightning: "#ffe27a", verisium: "#86e3cf",
    headhunter: "#ff9a86", ward: "#a5d8f3", charm: "#ffd98a", plain: "#f2f5f3",
  };
  const RARITY = ["", " rarity-magic", " rarity-rare"];

  const REF_WIDTH = 1920;
  const REF_HEIGHT = 1080;

  const esc = (text) => String(text).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
  const percent = (value) => `${Math.min(100, Math.max(0, Number(value) || 0)).toFixed(1)}%`;

  // 어두운 밑획을 같은 모양으로 한 번 더 그려, 흐림 효과 없이 밝은 바닥에서도 테두리가 보이게 한다.
  const icon = (id, size) => `<svg class="hp-icon" viewBox="0 0 48 48" width="${size}" height="${size}" aria-hidden="true">` +
    `<g class="hp-under">${ICONS[id]}</g><g class="hp-over">${ICONS[id]}</g></svg>`;
  const bar = (width, pct) => `<i class="hp-bar" style="width:${width}px"><u style="width:${percent(pct)}"></u></i>`;

  // 조각마다 값 하나를 받아 글(HTML)로 바꾼다. 값의 모양은 SAMPLES와 같다.
  const RENDER = {
    // [{ icon, count, name(이름도 보일 때) }]
    charge: (list) => list.map((c) => `<span class="hp-pip" style="color:${TONES[c.icon]}">${icon(c.icon, 28)}` +
      `${c.name ? `<small>${esc(c.name)}</small>` : ""}<b>${Number(c.count)}</b></span>`).join(""),
    // { shield: 채운 비율 또는 null, guard: 같은 꼴(용암 방패) }
    shield: (v) => `<span class="hp-stack">${[["ward", "ward", v.shield], ["fire", "fire", v.guard]]
      .filter(([, , pct]) => pct !== null && pct !== undefined)
      .map(([id, tone, pct]) => `<span class="hp-line" style="color:${TONES[tone]}">${icon(id, 20)}${bar(180, pct)}</span>`).join("")}</span>`,
    // { name, rarity, pct }
    foe: (v) => `<span class="hp-stack hp-foe" style="color:${TONES.ward}">` +
      `<small class="hp-foe-name${RARITY[v.rarity] || ""}">${esc(v.name)}</small>${bar(240, v.pct)}</span>`,
    // [{ value: "3초" 또는 "40/80", text, idle }]
    charm: (list) => list.map((c) => `<span class="hp-pip${c.idle ? " is-idle" : ""}" style="color:${TONES.charm}">${icon("charm", 28)}` +
      `${c.value ? `<b>${esc(c.value)}</b>` : ""}<span class="hp-word">${esc(c.text)}</span></span>`).join(""),
    // { level, points, key }
    level: (v) => `<span class="hp-big">유배자 ${Number(v.level)}</span>` +
      `${v.points > 0 ? `<span>패시브 ${Number(v.points)}점</span>${v.key ? `<kbd>${esc(v.key)}</kbd>` : ""}` : ""}`,
    // { title, note }
    map: (v) => `<span class="hp-mid">${esc(v.title)}</span><span>${esc(v.note)}</span>`,
    // { level, pct }
    xp: (v) => `<span class="hp-line" style="color:${TONES.plain}"><b>${Number(v.level)}</b>${bar(180, v.pct)}</span>`,
    // { shots, hits, pierced }. 맞은 것을 아직 확인하지 못했으면 빗나갔다고 하지 않는다(결정 464).
    shot: (v) => `<span>${!(v.hits > 0) ? `<b>${Number(v.shots)}</b>발 발사` : v.pierced || v.hits > v.shots
      ? `${Number(v.shots)}발, 적중 <b>${Number(v.hits)}</b>번` : `${Number(v.shots)}발 중 <b>${Number(v.hits)}</b>발 적중`}</span>`,
  };

  // 화면 배치에서 자리를 잡을 때 보이는 견본
  const SAMPLES = {
    charge: [{ icon: "endurance", count: 2 }, { icon: "frenzy", count: 1 }, { icon: "cold", count: 2 }],
    shield: { shield: 66, guard: null },
    foe: { name: "사비유르 올마린손", rarity: 0, pct: 60 },
    charm: [{ value: "3초", text: "빙결 면역" }],
    level: { level: 91, points: 90, key: "" },
    map: { title: "지도 4단계", note: "보스 남음, 부활 3번" },
    xp: { level: 91, pct: 30 },
    shot: { shots: 5, hits: 4, pierced: false },
  };

  // 결정 283: 화면 세로 1080 기준 배율(패널의 app.js와 같은 규칙)
  function uiScale(settings) {
    const auto = !settings || settings.auto !== false ? Math.max(1, window.innerHeight / REF_HEIGHT) : 1;
    const multiplier = Number(settings && settings.multiplier) || 1;
    return Math.min(4, Math.max(0.5, Math.round(auto * multiplier * 100) / 100));
  }

  // 조각의 가운데를 자리에 맞추고, 화면 밖으로 나가면 안으로 당긴다. 자리는 화면의 가로와 세로에 비례한다.
  function place(node, placement, ui) {
    const scale = ui * placement.scale;
    const width = node.offsetWidth * scale;
    const height = node.offsetHeight * scale;
    const fit = (center, size, full) => Math.round(Math.max(0, Math.min(full - size, center - size / 2)));
    const left = fit((placement.x / REF_WIDTH) * window.innerWidth, width, window.innerWidth);
    const top = fit((placement.y / REF_HEIGHT) * window.innerHeight, height, window.innerHeight);
    node.style.transform = `translate(${left}px, ${top}px) scale(${scale})`;
  }

  window.poeHudPieces = {
    REF_WIDTH, REF_HEIGHT, SAMPLES, uiScale, place,
    render: (id, value) => RENDER[id](value),
  };
})();
