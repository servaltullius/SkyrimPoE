// 결정 557: 젬마다 다른 문양. 모두 직접 그렸다(PoE2에서 뽑은 그림을 쓰지 않음, 결정 516).
// 48×48 칸에 [선, 채움] 순서로 적는다. 색은 부르는 쪽의 글자색을 따른다.
(() => {
  const o = (x, y, r) => `M${x - r} ${y}a${r} ${r} 0 1 0 ${2 * r} 0a${r} ${r} 0 1 0 ${-2 * r} 0`;
  const TIER_2 = "M18 43h4v4h-4zM26 43h4v4h-4z";
  const FLAG = "M9 45V4h25l-7 8 7 8H9";

  // 원소 관통 셋은 1.0에서 효과까지 같은 한 젬이다. 세 원소를 점 셋으로 그린 같은 문양을 쓴다.
  const elementalPierce = ["M4 28h38M35 21l7 7-7 7M28 7l-3 9 5 5M29 33l-3 6 3 6", `${o(13, 7, 4)}${o(7, 17, 4)}${o(19, 17, 4)}`];
  const pierce = ["M5 24h36M33 15l9 9-9 9M16 24a5 15 0 1 0 10 0a5 15 0 1 0-10 0"];
  const aftershock = ["M6 28h9l4-9 5 17 5-26 4 18h9"];
  const rapid = ["M7 9l11 14L7 37M19 9l11 14-11 14M31 9l11 14-11 14"];
  const enduring = ["M24 3l16 9v18l-16 9-16-9V12z", "M24 11l3 7 7 3-7 3-3 7-3-7-7-3 7-3z"];
  const multishot = ["M7 22h32M33 16l6 6-6 6M9 16L34 6M27 4l7 2-3 7M9 28l25 10M31 31l3 7-7 2"];

  const ART = {
    // 서리 폭탄은 맥동하는 보주, 원소 약화는 세 갈래 하강선으로 구분한다.
    "gem.FrostBomb": [`${o(24, 26, 13)}M24 17v18M16 21l16 10M32 21L16 31M8 16A19 19 0 0 0 9 37M40 16a19 19 0 0 1-1 21M21 12V7h6v5`, "M23 6l4-4 5 3-6 2z"],
    "gem.ElementalWeakness": ["M8 15v13l7 6M40 15v13l-7 6M24 11v30M15 33l9 9 9-9", "M4 11l4-7 4 7zM24 2l5 5-5 5-5-5zM36 11l4-7 4 7z"],
    "gem.FreezingMark": ["M6 18V7h11M31 7h11v11M6 30v11h11M31 41h11V30M24 10v28M12 17l24 14M12 31l24-14", "M24 16l7 8-7 8-7-8z"],
    "gem.Snipe": [`${o(28, 20, 12)}M4 44l26-26M4 44v-9M4 44h9M28 2v10M36 20h10M30 18l-9 1M30 18l-1 9`],
    "gem.Engage": ["M5 40l15-15M6 25l16 16M12 22L31 5l11-1-1 11-17 19M19 27L39 7M5 6l5 6M4 17h6M17 4v6", "M5 38l5 5-5 2-3-3z"],
    "gem.Eviscerate": ["M5 24l17-17-5 13h11l-17 20 5-16zM25 39l16-17-9 1 7-16M4 43l37-37", "M37 4h8v8z"],
    "gem.Sandblast": ["M5 16c0-13 38-13 38 0S8 27 8 17s25-9 25-2-16 6-16 2M10 29c8 5 24 4 29-2M16 37q9 4 17-1", o(23, 44, 2)],
    "gem.WindDancer": ["M4 18h23c12 0 12-14 3-14-5 0-6 4-6 6M3 25h34c8 0 8-9 4-10M10 32h16c12 0 11 12 3 12l-4-2", "M9 7l8 4-4 3-4-1z"],
    "gem.GhostDance": ["M7 24c0-24 34-24 34 0v17l-9-6-8 9-8-9-9 6zM3 23l4 4M45 23l-4 4", "M13 18l8 4-2 5-5-2zM35 18l-8 4 2 5 5-2z"],
    "gem.InfernalCry": ["M28 14q12 10 0 20M35 8q18 16 0 32M8 13l-5-6M8 35l-5 6", "M17 4c-1 10-13 14-13 25a11 11 0 1 0 22 0c0-7-2-10-5-13 0 6-5 6-5 6s5-9 1-18z"],
    "gem.WhispersOfTheDamned": [`${o(13, 24, 9)}${o(35, 24, 9)}M13 24h22M9 8Q24 0 39 8M9 40q15 8 30 0`, `${o(13, 24, 3.5)}${o(35, 24, 3.5)}`],
    // 주문
    "gem.Spark": ["M5 12l6 3M43 36l-6-3M6 35l5-3M42 12l-5 3", "M27 4L12 27h9l-3 17 18-25H26z"],
    "gem.Fireball": [`${o(30, 30, 12)}M20 23C14 19 9 13 7 5c6 3 12 5 17 11M32 18c-1-6-4-10-9-13 9 0 16 5 18 14M18 32C12 33 7 30 4 25c1 9 7 15 15 17`, o(30, 30, 5)],
    "gem.FrostBolt": [`${o(27, 24, 15)}M27 15v18M19 19.5l16 9M35 19.5l-16 9M5 14c2 2 3 3 6 4M3 24h6M5 34c2-2 3-3 6-4`],
    "gem.FrostDarts": ["M39 9L17 11l-6 4 7 2zM39 39l-22-2-6-4 7-2z", "M44 24l-29-4-9 4 9 4z"],
    "gem.BallLightning": [`${o(24, 24, 12)}M24 2l-3 4 5 2-2 4M46 24l-4-3-2 5-4-2M24 46l3-4-5-2 2-4M2 24l4 3 2-5 4 2`, "M26 15l-8 10h5l-2 8 9-11h-5z"],
    "gem.Arc": ["M8 38l6-12 6 6 6-17 6 8 8-14", `${o(8, 38, 3.5)}${o(26, 15, 3.5)}${o(40, 9, 3.5)}`],
    "gem.IceNova": ["M24 5v38M7.5 14.5l33 19M40.5 14.5l-33 19M24 12l-5-5M24 12l5-5M24 36l-5 5M24 36l5 5M14 18l-7 1.5M14 18l-2-7M34 30l7-1.5M34 30l2 7M34 18l7 1.5M34 18l2-7M14 30l-7-1.5M14 30l-2 7"],
    // 활·석궁
    "gem.LightningArrow": ["M41 7L29 18l4 4-13 4 3 5L9 39M29 8l12-1-1 12M9 39l-5-1M9 39l1 5"],
    "gem.IceShot": ["M7 41L31 17M7 41v-7M7 41h7M12 36v-7M12 36h7M33 27l11 1M21 15L20 4M31 33l6 7M15 17L8 11", "M43 5l-4 16-12-12z"],
    "gem.PoisonBurstArrow": [`M4 44l20-20M4 44v-7M4 44h7${o(31, 17, 10)}${o(42, 34, 4)}${o(14, 7, 4)}`, `${o(31, 17, 4)}`],
    "gem.StormcallerArrow": ["M14 21a7 7 0 0 1-1-14 10 10 0 0 1 19-1 7.5 7.5 0 0 1 3 15M11 41a13 4 0 1 0 26 0a13 4 0 1 0-26 0", "M27 14l-9 13h6l-3 12 10-16h-6z"],
    "gem.FragmentationRounds": ["M3 24h20M8 19v10M23 24l13-11M23 24h15M23 24l13 11", "M34 7l9 1-6 7zM38 19l8 5-8 5zM37 33l6 7-9 1z"],
    "gem.HailstormRounds": ["M19 5l-5 17M31 8l-5 18M43 5l-5 17", "M13 25l6 3v7l-6 3-6-3v-7zM25 31l6 3v7l-6 3-6-3v-7zM37 25l6 3v7l-6 3-6-3v-7z"],
    "gem.RainOfArrows": ["M11 6v26M24 3v32M37 6v26M7 5l4 4 4-4M20 2l4 4 4-4M33 5l4 4 4-4", "M11 41l-5-10h10zM24 45l-5-10h10zM37 41l-5-10h10z"],
    "gem.SnipersMark": [`${o(24, 24, 15)}M24 3v13M24 32v13M3 24h13M32 24h13`, o(24, 24, 3.5)],
    // 근접
    "gem.Cyclone": ["M24 25c0-4 6-4 7 1 1 7-7 11-13 8-8-4-9-15-2-21 9-8 24-3 26 9 1 9-3 16-10 20M5 15c2-4 4-6 7-9M4 29c1 6 4 11 9 14"],
    // 켜 두는 스킬
    "gem.Archmage": [`${o(24, 24, 19)}M24 5l16.5 28.5h-33z`, o(24, 24, 4.5)],
    "gem.IronWard": ["M10 6h28v20c0 9-7 14-14 17-7-3-14-8-14-17zM10 16h28M24 6v37M10 27h28"],
    "gem.ArcticArmour": ["M24 4l16 6v13c0 10-7 17-16 21C15 40 8 33 8 23V10zM24 14v20M15.5 19l17 10M32.5 19l-17 10"],
    "gem.TimeOfNeed": ["M12 5h24M12 43h24M14 5c0 11 8 12 8 19s-8 8-8 19M34 5c0 11-8 12-8 19s8 8 8 19", "M18 40c1-6 4-7 6-9 2 2 5 3 6 9z"],
    "gem.CombatFrenzy": ["M24 3l6 15 15 6-15 6-6 15-6-15-15-6 15-6z", "M24 15l3 6 6 3-6 3-3 6-3-6-6-3 6-3z"],
    "gem.ChargeRegulation": [`${o(24, 11, 7)}${o(11, 34, 7)}${o(37, 34, 7)}M20 17l-6 11M28 17l6 11M18 34h12`, `${o(24, 11, 2.5)}${o(11, 34, 2.5)}${o(37, 34, 2.5)}`],
    "gem.SiphonElements": ["M24 4c11-1 18 11 11 19M44 34c-5 10-19 10-22 0M7 34C1 25 7 13 17 15M40 16l-5 7-7-5M27 40l-5-6-6 6M9 17l8-2 1 9", o(24, 24, 4)],
    "gem.WarBanner": ["M24 3v42M9 7h30v25l-15-7-15 7z", "M15 12h18v9l-9-4-9 4z"],
    "gem.SoulOffering": ["M7 30h34c0 8-7 14-17 14S7 38 7 30zM24 26c-8-4-9-10-4-16 2-3 2-5 1-8 8 3 11 9 10 15-1 4-3 7-7 9z", o(24, 18, 2.5)],
    "gem.HeraldOfIce": [`${FLAG}M34 26v20M25.5 31l17 10M42.5 31l-17 10`],
    "gem.HeraldOfAsh": [`${FLAG}M35 24c1 6 8 8 8 14a8 8 0 0 1-16 0c0-4 3-6 4-9 2 1 2 3 2 5 2-3 3-6 2-10z`],
    "gem.HeraldOfThunder": [FLAG, "M37 24L26 37h6l-3 10 12-14h-6z"],
    "gem.HeraldOfPlague": [`${FLAG}M34 24c5 6 8 9 8 14a8 8 0 0 1-16 0c0-5 3-8 8-14z`, o(34, 38, 3)],
    "gem.CastOnCriticalStrike": [`${o(24, 24, 16)}M24 2v8M24 38v8M2 24h8M38 24h8`, "M27 11L15 26h7l-3 12 13-17h-7z"],
    "gem.CastOnElementalAilment": [`${o(24, 24, 21)}M24 5c1 4 6 6 6 11a6 6 0 0 1-12 0c0-3 2-4 3-7 2 1 2 2 2 3 1-2 2-4 1-7zM15 26v12M10 29l10 6M20 29l-10 6`, "M35 24l-8 9h5l-2 8 8-10h-5z"],
    // 폭발
    "gem.Snap": ["M24 2v9M24 37v9M2 24h9M37 24h9M8 8l7 7M33 33l7 7M40 8l-7 7M15 33l-7 7", "M24 14l3 7 7 3-7 3-3 7-3-7-7-3 7-3z"],

    // 보조
    "sup.MagnifiedArea2": [`${o(24, 21, 7)}M32 14l9-9M34 5h7v7M16 29l-9 9M7 31v7h7M16 14L7 5M7 12V5h7M32 29l9 9M34 38h7v-7`, o(24, 21, 2.5) + TIER_2],
    "sup.ProlongedDuration2": ["M9 5h30M9 38h30M13 5c0 14 7 13 11 17 4-4 11-3 11-17M13 38c0-12 7-12 11-16 4 4 11 4 11 16", "M17 12h14l-7 7zM17 35l7-6 7 6z" + TIER_2],
    "sup.CooldownRecovery2": ["M38 13A16 16 0 1 0 40 26M38 4v10H28M23 12v11l9 5", o(23, 23, 3) + TIER_2],
    "sup.RapidAttacks2": ["M5 36L27 14M15 37l23-23M6 24L23 7M4 13l8-8", "M31 6l12-3-3 12z" + TIER_2],
    "sup.ElementalArmament2": ["M10 36l8-8M10 22l14 14M17 25L32 6l9-2-1 10-19 15M5 14l3-6 2 6 5 2-7 3z", "M33 25l-6 8h5l-2 6 10-10h-6l3-4z" + TIER_2],
    "sup.CloseCombat2": ["M3 8l12 13L3 34M45 8L33 21l12 13M24 4v9M24 29v9", "M24 12l6 9-6 9-6-9z" + TIER_2],
    "sup.Multishot1": multishot,
    "sup.Multishot2": [multishot[0], TIER_2],
    "sup.Chain1": ["M21 29l-4 4a8 8 0 0 1-11-11l6-6a8 8 0 0 1 11 0M27 19l4-4a8 8 0 0 1 11 11l-6 6a8 8 0 0 1-11 0M19 29l10-10"],
    "sup.Fork": ["M5 24h17l17-14M22 24l17 14M30 8l9 2-2 9M37 29l2 9-9 2", o(22, 24, 3.5)],
    "sup.Pierce1": pierce,
    "sup.Pierce2": [pierce[0], TIER_2],
    "sup.SpellEcho": ["M24 11a16 16 0 0 1 0 26M31 6a23 23 0 0 1 0 36", o(16, 24, 5)],
    "sup.Unleash": [`${o(24, 30, 10)}${o(9, 13, 6)}${o(39, 13, 6)}M13 18l4 5M35 18l-4 5M24 4v10M20 8l4-4 4 4`, o(24, 30, 4)],
    "sup.ControlledDestruction": ["M14 5H5v9M34 5h9v9M14 43H5v-9M34 43h9v-9", "M24 11l3 8 8-4-4 8 6 5-8 1-1 8-5-6-7 5 1-9-7-3 8-4-1-7z"],
    "sup.MagnifiedArea1": [`${o(24, 24, 8)}M32 16L43 5M35 5h8v8M16 32L5 43M13 43H5v-8M16 16L5 5M13 5H5v8M32 32l11 11M35 43h8v-8`, o(24, 24, 3)],
    "sup.ConcentratedArea": ["M24 5v10M20 11l4 4 4-4M24 43V33M20 37l4-4 4 4M5 24h10M11 20l4 4-4 4M43 24H33M37 20l-4 4 4 4", o(24, 24, 5)],
    "sup.PinpointCritical": [`${o(21, 27, 17)}${o(21, 27, 9)}M44 4L23 25M36 4h8v8`, o(21, 27, 3)],
    "sup.Brutality1": ["M8 38l10-28 6 12 6-16 10 32M8 38h32"],
    "sup.HeavySwing": ["M8 40l16-17M22 15l11 11M20 17l9-10 13 12-10 9zM8 14l5 4M14 7l2 6M5 23h6"],
    "sup.FirePenetration1": elementalPierce,
    "sup.ColdPenetration": elementalPierce,
    "sup.LightningPenetration": elementalPierce,
    "sup.DeadlyHerald": [FLAG, "M34 24l3 8 8 3-8 3-3 8-3-8-8-3 8-3z"],
    "sup.Aftershock1": aftershock,
    "sup.Aftershock2": [aftershock[0], TIER_2],
    "sup.FistOfWar1": ["M7 26v-8a4 4 0 0 1 8 0v8M15 26V13a4 4 0 0 1 9 0v13M24 26V13a4 4 0 0 1 9 0v13M33 26v-8a4 4 0 0 1 8 0v14c0 7-5 11-11 11H18C12 43 7 39 7 32v-6h20a4 4 0 0 1 0 8H17"],
    "sup.RapidCasting1": rapid,
    "sup.RapidCasting2": [rapid[0], TIER_2],
    "sup.Poison1": ["M24 4c8 11 14 17 14 25a14 14 0 0 1-28 0c0-8 6-14 14-25z", `${o(20, 31, 3.5)}${o(28, 24, 2.5)}${o(28, 35, 2)}`],
    "sup.EnduringImpact1": enduring,
    "sup.EnduringImpact2": [enduring[0], enduring[1] + TIER_2],

    // 스카이림 원본 공격
    "attack:MeleeStrike": ["M42 5L18 29M42 5l-10 1-18 19 8 8L41 15zM9 25l13 13M15 32l-9 9"],
    "attack:MeleeSlam": ["M24 4v21M15 25h18v9H15zM5 43h10l4-5 5 6 5-6 4 5h10M8 28l4 3M40 28l-4 3"],
    "attack:Bow": ["M15 4c17 6 17 34 0 40M15 4v40M5 24h37M35 17l7 7-7 7M5 24l4-4M5 24l4 4"]
  };

  // 젬 표에 없는 것은 종류로 그린다. 원본 주문은 속성으로 나눈다.
  const FIRE = ["M25 4c2 9 13 13 13 25a14 14 0 0 1-28 0c0-7 5-9 7-15 3 2 4 5 4 8 4-4 6-10 4-18z"];
  const COLD = ["M24 5v38M7.5 14.5l33 19M40.5 14.5l-33 19M19 9l5 5 5-5M19 39l5-5 5 5"];
  const LIGHTNING = ["M28 4L11 27h10l-4 17 20-25H26z"];
  const KIND = {
    spell: ["M24 4l5 15 15 5-15 5-5 15-5-15-15-5 15-5z"],
    attack: ["M8 8l27 27M40 8L13 35M29 40l11-11M8 29l11 11M36 36l6 6M12 36l-6 6"],
    buff: ["M24 5l15 6v12c0 10-6 16-15 20-9-4-15-10-15-20V11z", "M24 14l3 7 7 3-7 3-3 7-3-7-7-3 7-3z"],
    meta: ["M16 5h16l11 11v16L32 43H16L5 32V16z", o(24, 24, 6)],
    support: [`${o(24, 24, 17)}M24 16v16M16 24h16`],
    native: [`${o(24, 24, 7)}M24 4v8M24 36v8M4 24h8M36 24h8M10 10l5 5M33 33l5 5M38 10l-5 5M15 33l-5 5`]
  };
  const PLUS = ["M24 13v22M13 24h22"];

  const SVG = "http://www.w3.org/2000/svg";
  function draw([lines, solid], extraCls) {
    const svg = document.createElementNS(SVG, "svg");
    svg.setAttribute("viewBox", "0 0 48 48");
    svg.setAttribute("class", `gem-art${extraCls ? ` ${extraCls}` : ""}`);
    svg.setAttribute("aria-hidden", "true");
    for (const [d, cls] of [[solid, "solid"], [lines, "lines"]]) {
      if (!d) continue;
      const path = document.createElementNS(SVG, "path");
      path.setAttribute("d", d);
      path.setAttribute("class", cls);
      svg.appendChild(path);
    }
    return svg;
  }

  function artFor(gem, tone) {
    if (ART[gem.gemId]) return ART[gem.gemId];
    if (tone === "native") {
      const tags = gem.tags || [];
      if (tags.includes("화염")) return FIRE;
      if (tags.includes("냉기")) return COLD;
      if (tags.includes("번개")) return LIGHTNING;
    }
    return KIND[tone] || KIND.spell;
  }

  window.poeGemArt = {
    draw: (gem, tone, extraCls) => draw(artFor(gem, tone), `tone-${tone}${extraCls ? ` ${extraCls}` : ""}`),
    plus: (extraCls) => draw(PLUS, extraCls),
    has: (gemId) => Boolean(ART[gemId])
  };
})();
