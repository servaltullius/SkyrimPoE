(() => {
  "use strict";

  // 게임 중 표시와 화면 배치의 미리 보기 자료. window.POE_HUD_LAYOUT은 hud-layout.json이다(serve.py가 붙임).
  // 패널 페이지에서는 다른 미리 보기에 배치 자료를 넘기고, /hud.html에서는 ?state=의 장면을 그린다.
  const KEY_LABELS = { skills: "K", tree: "L", gear: "O", maps: "U", layout: "" };
  const layout = { ...window.POE_HUD_LAYOUT, keyLabels: KEY_LABELS };

  window.poePreviewHud = {
    layout,
    panel: () => ({
      panelKeys: { skills: 0x25, tree: 0x26, gear: 0x18, maps: 0x16, layout: 0 },
      hudLayout: layout, settingsMenuInstalled: true,
    }),
    // 화면 배치를 저장하는 명령이면 처리하고 true를 돌려준다.
    command(cmd) {
      if (cmd.op !== "saveHudLayout") return false;
      for (const piece of layout.pieces) Object.assign(piece, cmd.pieces[piece.id]);
      window.poeToast(JSON.stringify({ ok: true, message: "화면 배치를 저장했습니다.", op: cmd.op }));
      return true;
    },
  };

  if (!document.getElementById("hud-root")) return;

  const calm = {
    session: 1, exileLevel: 90, exileXp: 300, exileReqXp: 1000, unallocatedPoints: 0, esCurrent: 380, esMax: 380,
    guardShield: 0, guardMax: 0, hhStacks: 0, charges: [0, 0, 0], infusions: [0, 0, 0, 0], bowShot: null,
    charms: [{ occupied: true, koName: "해동 호신부", charges: 40, maxCharges: 80, active: false }],
    charmEffects: [],
    mapActive: false,
  };
  const fight = {
    charges: [2, 1, 0], infusions: [0, 2, 0, 0], esCurrent: 250, exileXp: 340,
    bowShot: { id: 7, slot: 0, primary: 1, extra: 4, plannedExtra: 4, pierces: 0, hits: 4 },
  };
  const ward = { charms: [{ ...calm.charms[0], active: true }], charmEffects: [{ text: "빙결 면역", secondsLeft: 3 }] };
  const foe = { visible: true, fighting: true, name: "사비유르 올마린손", rarity: 0, current: 90, max: 150, fillPermille: 600 };
  const map = { mapActive: true, mapInCell: true, mapTier: 4, mapUsesRevives: true, mapRevivesRemaining: 3 };
  const STATES = {
    calm: {},
    fight,
    charm: { ...fight, ...ward },
    map,
    level: { exileLevel: 91, exileXp: 20, unallocatedPoints: 90 },
    everything: { ...fight, ...map, exileLevel: 91, unallocatedPoints: 90, guardShield: 60, guardMax: 100, hhStacks: 3,
      charges: [3, 2, 1], infusions: [1, 2, 1, 1], ...ward },
  };

  window.poePreviewHud.draw = (state) => {
    window.poeSetHudLayout(JSON.stringify(layout));
    window.poeUpdateHud(JSON.stringify(calm));
    window.poeUpdateHud(JSON.stringify({ ...calm, ...STATES[state] }));
    const fighting = ["fight", "charm", "everything"].includes(state);
    window.poeUpdateEnemyEs(JSON.stringify(fighting ? foe : { visible: false }));
  };
  const options = new URLSearchParams(location.search);
  const state = options.get("state");
  const preset = { need: "need", all: "on" }[options.get("preset")];
  if (preset) layout.pieces.forEach((piece) => { piece.when = preset; });
  if (state in STATES) window.poePreviewHud.draw(state);
})();
