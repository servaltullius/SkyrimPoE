(() => {
  "use strict";
  const query = new URLSearchParams(location.search);
  if (query.get("panel") !== "maps") return;

  window.addEventListener("DOMContentLoaded", () => {
    const scenario = query.get("map") || "active";
    const arena = scenario === "arena";
    const tiers = Array.from({ length: 16 }, (_, i) => ({
      tier: i + 1, areaLevel: i + 65, completed: i < 4,
      dungeonName: ["엠버샤드 광산", "소나무달 동굴", "아이언바인드 무덤", "그늘진 숲"][i % 4],
    }));
    const maps = {
      usesRevives: true, deathInterceptEnabled: scenario !== "external",
      active: {
        active: !["empty", "ended", "unavailable"].includes(scenario), isArena4: arena,
        tier: 11, dungeonName: arena ? "4차 전직 결투장" : tiers[10].dungeonName,
        areaLevel: 75, bossKilled: false, inMapCell: scenario !== "outside",
        revivesRemaining: arena || scenario === "outside" || scenario === "failed" ? 0 : 3,
        failed: scenario === "failed", arenaPhase: 2,
      },
      lastEndReason: scenario === "ended" ? "결투장을 떠나 도전이 종료되었습니다." : "",
      packAvailable: scenario !== "unavailable", packUnavailableReason: "지도 팩을 불러올 수 없습니다.",
      travelInProgress: scenario === "travel", travelKind: "지도 귀환",
      tributeCount: 1, arena4CanEnter: true, arena4MilestonesCompleted: 3,
      atlas: { tiers, atlasTierPoints: 4, highestTierCleared: 4, totalMapsCleared: 6, milestonePassivePoints: 6 },
      bagMaps: scenario === "empty" ? [] : [{ tier: 11, displayName: "T11 웨이스톤", baseFormId: 1, count: 2 }],
    };
    maps.inPackCell = maps.active.active && maps.active.inMapCell;
    let tab = "maps";
    function update() {
      window.poeUpdatePanel(JSON.stringify({
        ...window.poePreviewHud.panel(), activeTab: tab, contentGeneration: 1, gemGeneration: 1,
        contentFeatures: { mapEntry: true, crafting: true }, maps, slots: [], inventory: [], stats: {},
      }));
    }
    window.poeCommand = (message) => {
      const cmd = JSON.parse(message);
      if (window.poePreviewHud.command(cmd)) return update();
      if (cmd.op === "close") return window.poeOnPanelClose();
      if (cmd.op === "switchTab") tab = cmd.tab;
      if (cmd.op === "mapOpen" || cmd.op === "mapOpenArena4") {
        maps.active.active = true;
        maps.active.failed = false;
        maps.active.isArena4 = cmd.op === "mapOpenArena4";
        maps.active.revivesRemaining = maps.active.isArena4 ? 0 : 5;
        maps.active.dungeonName = maps.active.isArena4 ? "4차 전직 결투장" : tiers[10].dungeonName;
        maps.active.inMapCell = maps.inPackCell = true;
        if (maps.active.isArena4) maps.tributeCount--;
        else if (--maps.bagMaps[0].count === 0) maps.bagMaps.shift();
        maps.lastEndReason = "";
      }
      if (cmd.op === "mapReturnPortal" || cmd.op === "mapAbandon") {
        maps.active.inMapCell = maps.inPackCell = false;
        if (cmd.op === "mapAbandon" || maps.active.isArena4 || maps.active.failed) {
          maps.active.active = false;
          maps.lastEndReason = cmd.op === "mapAbandon" ? "회차를 포기했습니다." :
            maps.active.isArena4 ? "결투장을 떠나 도전이 종료되었습니다." : "부활 소진 후 사망으로 회차가 종료되었습니다.";
        }
      }
      if (cmd.op === "mapReenter") maps.active.inMapCell = maps.inPackCell = true;
      update();
    };
    window.poeOnPanelOpen(JSON.stringify({ tab }));
    update();
  });
})();
