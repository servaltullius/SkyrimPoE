// 결정 557: 젬마다 다른 문양. 모두 직접 그렸다(PoE2에서 뽑은 그림을 쓰지 않음, 결정 516).
// 48×48 칸에 [선, 채움] 순서로 적는다. 색은 부르는 쪽의 글자색을 따른다.
(() => {
  const o = (x, y, r) => `M${x - r} ${y}a${r} ${r} 0 1 0 ${2 * r} 0a${r} ${r} 0 1 0 ${-2 * r} 0`;
  const TIER_3 = "M14 43h4v4h-4zM22 43h4v4h-4zM30 43h4v4h-4z";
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
    // 활·석궁. 회오리 사격은 옆에서 날아드는 화살과 두 고리, 회오리 주문은 수직 깔때기다.
    "gem.GasArrow": ["M5 5l20 20M5 13V5h8M12 19v-7h7M14 39a7 7 0 1 1 0-14M26 16q8-6 12 4a7 7 0 0 1 4 12q0 10-12 9M20 39q3 6 8 3", `M29 29l-12-3 9-9z${o(34, 26, 2.5)}${o(17, 33, 2.5)}`],
    "gem.Barrage": ["M7 10h20M4 24h31M7 38h20M9 6l4 4-4 4M6 20l4 4-4 4M9 34l4 4-4 4", "M36 10l-11-6v12zM45 24l-12-6v12zM36 38l-11-6v12z"],
    "gem.TornadoShot": ["M3 25h25M4 19l6 6-6 6M33 16c-15 6-23-9-6-11 17-2 24 9 11 15M38 25c6 9-8 14-19 8M22 41q10 6 14-3", "M33 25l-12-7 3 7-3 7z"],
    "gem.IceTippedArrows": ["M12 23v18M24 16v28M36 23v18M7 36l5-4 5 4M31 36l5-4 5 4M19 40l5-4 5 4", "M12 7l-6 12 6 5 6-5zM24 2l-6 11 6 5 6-5zM36 7l-6 12 6 5 6-5z"],
    "gem.OilGrenade": ["M16 11h16v6a15 15 0 1 1-16 0zM24 11V5h11l7 9M15 18h18M6 44h10M32 44h10", "M24 21c-2 5-6 7-6 11a6 6 0 0 0 12 0c0-4-4-6-6-11z"],
    "gem.IncendiaryShot": ["M4 24h18M6 19v10M10 11l10 5M10 37l10-5M18 5l8 5M18 43l8-5", "M28 5c5 2 11 9 9 15l6-4c5 12-1 22-14 24-10-9-7-16-2-22l2 7q7-7 1-20z"],
    "gem.ProjectedMirage": ["M5 40q2-13 11-15a9 9 0 1 1 9-1M17 41q0-8 9-11M31 5q19 17 0 37V5M24 23h20M40 18l5 5-5 5", "M10 38l4-8 4-1-4 10z"],

    // 은신·단검과 이동. 눈을 가리는 선, 그림자 둘, 갈고리 발톱으로 실루엣을 나눈다.
    "gem.Shroud": ["M4 25q6-12 17-12M44 23Q37 35 27 35M4 13q-2-7 7-7h8M29 42h8q8 0 7-7M6 42L42 6", "M15 23q0-9 10-8zM33 25q0 9-10 8z"],
    "gem.Eclipse": [`M24 3v5M24 40v5M3 24h5M40 24h5M9 9l4 4M35 35l4 4M39 9l-4 4M13 35l-4 4${o(24, 24, 14)}`, "M16 13a14 14 0 1 0 21 16 13 13 0 0 1-21-16z"],
    "gem.WhirlingBlades": ["M4 29q2-18 23-16c18 4 12 24-1 23q-12-1-8-11M15 43q16 4 25-9", "M8 14L24 3l6 3-6 3zM36 16l9 12-4 5-3-5zM17 40L3 30l3-4 5 2z"],
    "gem.BladeOfNight": ["M17 5a19 19 0 1 0 25 25A18 18 0 0 1 17 5M22 24l7-7M20 18l10 10M28 20L41 7", "M27 15L45 3l-9 18-5-2z"],
    "gem.ShadowAssault": ["M4 26q0-13 9-19l7 6-8 10M15 41q-9-1-11-9M21 27c0-9 6-18 13-20q10 7 10 20l-9 9-8-4M7 43l33-24", "M26 19l7 2-4 5zM36 16l5-2-3 7z"],
    "gem.EtherealKnives": ["M24 31v13M18 31h12M14 34l-7 7M9 31l8 8M34 34l7 7M39 31l-8 8", "M24 2l-5 19 5 10 5-10zM4 11l2 14 8 6-2-10zM44 11l-8 10-2 10 8-6z"],
    "gem.Pounce": ["M4 30Q13 5 38 6M11 34Q21 16 39 15M36 36l6 5M6 17l4-7", `${o(21, 30, 3)}${o(29, 25, 3)}${o(37, 24, 3)}${o(43, 30, 2.5)}M25 36q7-13 14-1l1 5q-2 4-8 1-10 5-7-5z`],

    // 칼날·방패·강타
    "gem.RendingDash": ["M4 16h16M6 25h8M5 35h6M16 43l9-10M21 25l11 11M24 27L34 9l10-5-3 12-12 16", "M10 4l16 11-9 3 3-5zM31 28l13 1-5 4z"],
    "gem.ShockAndAwe": ["M21 17L35 3l6 6-13 14M11 16l18 18M6 39l13-14M3 10l8 1M13 4l3 6", "M37 19l-9 13h6l-4 14 14-18h-8z"],
    "gem.SlicingWinds": ["M9 43l12-13M13 24l12 12M21 25L39 4l4 1-2 7-16 17M4 12q12 13 34 5M6 6q8 7 17 6M29 40q12-2 15-10"],
    "gem.GladiatorsProwess": ["M5 6l12 4 21 25M42 5l-10 4L10 35M32 40l11-10M5 30l11 10M7 42l5-6M41 42l-5-6M4 23q7-5 14-5M44 23q-7-5-14-5", "M24 15l4 9-4 8-4-8z"],
    "gem.EchoingStrikes": ["M26 5L7 24l5 5 19-19 1-7zM4 23l10 10M17 33L37 13M25 39l18-18M29 44l14-14", "M5 29l5 5-5 6-3-4z"],
    "gem.BladeConduit": ["M24 44V13M16 13h16M19 6h10M18 18v12l6 14 6-14V18M4 40l8-6M36 34l8 6", "M11 4L3 20h6L4 32l12-17h-6zM38 4l-6 12h5l-4 13 12-17h-7z"],
    "gem.BladeVortex": [`${o(24, 24, 5)}M10 13a18 18 0 0 1 24-4M39 15a18 18 0 0 1-6 25M22 42A18 18 0 0 1 6 23`, "M12 8l9 9-16 4zM35 6l8 11-15-1zM36 39l-14 6 2-14z"],
    "gem.BloodiedBlade": ["M4 34L17 21M6 18l15 14M15 22L34 5h9l-2 9-19 13M11 39L38 17M5 44q12-2 17-8", "M35 25c-3 6-7 8-7 13a7 7 0 1 0 14 0c0-5-5-9-7-13z"],
    "gem.ResonatingShield": ["M14 11l10-5 10 5v15q0 9-10 16-10-7-10-16zM9 11q-7 12 1 23M39 11q7 12-1 23M4 14Q0 24 4 31M44 14q4 10 0 17", "M24 13l5 10-5 10-5-10z"],
    "gem.ArmourBreaker": ["M23 5L7 10v12q0 13 12 20l-1-12 4-6-6-7zM32 5l10 5v13q0 11-14 20l4-12-4-7 5-8z", "M30 3L19 22h6l-3 16 9-18h-6z"],
    "gem.LeapSlam": ["M4 29Q6 6 24 6q12 1 14 12M31 12l7 6 4-9M6 43h10l5-5 5 5h17M13 36l-7-5M35 34l8-7", "M12 17l14 5-2 5 8 4-3 7-15-7 2-5-6-3z"],
    "gem.Sunder": ["M5 37l9-2 3 7 11-2 3-8 12-3M8 28l12-3 3 6 9-7 9-2M12 16l10-4 2 5 10-6M18 6l9-3", "M16 31l9-8-1 5 7-2-12 11 1-7z"],
    "gem.Earthshatter": ["M3 42h9l5-6h13l6 6h9M5 34L3 16l9 6 4 10M43 34l2-18-9 6-4 10M24 11v19", "M24 2l-8 14 4 17h8l4-17z"],
    "gem.Earthrend": ["M3 15h11l3 8 8-11 2 10 7-7h11M3 28h10l4 7 6-10M34 28h10M8 42l16-7", "M35 3l-1 18-10 9 5 3-4 13 16-19-6-3z"],
    "gem.ForgeHammer": ["M6 30h35l-8 6v6H18l-1-6H9zM23 36h9M8 12l-4 4M8 22H3M38 22h7", "M15 4h19v11h-6v12h-7V15h-6z"],

    // 주문·지대. 속성과 작용 지점을 함께 표시한다.
    "gem.Despair": ["M8 5q0 9-4 15 8 12 20 12t20-12q-4-6-4-15M12 10q12 11 24 0M24 30v14M16 38l8 6 8-6", "M10 18l9 3-3 6zM38 18l-9 3 3 6z"],
    "gem.Tornado": ["M4 9Q26-2 43 9C48 15 18 18 8 14Q3 9 27 8M7 21q19 5 34-2M11 28q16 4 25-3M16 35q9 1 15-3M20 41l7-2", "M19 45l10-9-1 8z"],
    "gem.Comet": ["M22 20L41 4l-8 18M11 24L25 7M30 33l14-16M10 27l10-3 7 8-2 9-12 3-8-7z", "M11 33l8-6 4 8-9 5z"],
    "gem.Contagion": [`${o(22, 26, 10)}${o(10, 10, 5)}${o(37, 12, 6)}${o(37, 38, 5)}M14 14l3 3M30 19l3-3M30 32l3 3M14 35l-5 6`, `${o(22, 26, 4)}${o(8, 41, 3)}${o(37, 12, 2)}`],
    "gem.Entangle": ["M12 43q15-10 15-20C27 9 8 14 12 25q5 9 13-1M36 43q-9-7-5-14c10-18 9-22 4-25M21 43Q7 33 4 21M24 16Q14 12 15 4", "M33 27q10-12 12-6-1 10-12 6zM9 20Q0 14 4 9l8 6zM23 12l1-10 6 6z"],
    "gem.OrbOfStorms": [`${o(24, 20, 11)}M24 2v4M5 14l5 2M43 14l-5 2M4 38l9-7M44 38l-9-7M13 41q11 5 22 0`, "M25 11l-8 11h6l-2 7 10-13h-7zM22 34h5l-3 7z"],
    "gem.FrostWall": ["M4 39V19l7-9 6 8v19M17 18l7-14 7 14v19M31 18l7-8 6 9v20M4 39l20 5 20-5M11 12v13M37 12v13", "M24 10l-4 15 4 13 4-13z"],
    "gem.Thunderstorm": ["M10 21C1 18 3 7 14 9 18-1 32 1 34 10c10-2 14 10 4 12H11M8 28l-4 6M13 35l-5 8M41 28l-5 8M32 40l-3 5", "M23 14l-9 17h7l-5 14 16-20h-8l5-11z"],
    "gem.LivingBomb": [`${o(23, 27, 16)}M17 10V6h12v5M29 6q6-5 9 0M38 11v3M42 8h3M6 28h9l4-8 6 15 4-7h10`, `${o(38, 7, 3)}`],
    "gem.Firestorm": ["M7 11l-4 8M23 3l-5 10M41 4l-5 11M10 42h28M3 35l5 2M45 35l-5 2", "M15 11C9 17 4 21 5 27a6 6 0 0 0 11-2zM29 10c-4 8-13 16-11 23a7 7 0 0 0 13-5zM43 16q-13 10-9 16 9 5 9-16z"],
    "gem.ManaTempest": ["M7 24C4 9 22 4 29 8M37 14q7 5 5 16M40 34q-7 12-25 7M9 39l-6-7 8-2M28 3l6 6-8 3", "M23 12c-4 10-9 11-9 17a9 9 0 1 0 18 0c0-6-6-11-9-17z"],

    // 소환·공물과 함성
    "gem.RavenousSwarm": ["M22 18q-9-16-17-7-4 10 14 13-11 5-6 12 7 3 10-8M26 18q9-16 17-7 4 10-14 13 11 5 6 12-7 3-10-8M24 15l-5-9M24 15l5-9", `${o(24, 17, 4)}M20 23h8l-4 20z${o(5, 33, 2)}${o(39, 42, 2.5)}`],
    "gem.PainOffering": ["M5 32h38l-9 9H14zM8 12l8 6M40 12l-8 6M9 25l6 2M39 25l-6 2M14 5l10 8L34 5", "M24 3l-6 18 6 14 6-14z"],
    "gem.SkeletalStormMage": ["M8 27c-8-5-4-20 9-20s17 15 9 20v10H8zM13 32v5M21 32v5M40 20v23M34 24h11", `${o(12, 20, 3)}${o(22, 20, 3)}M41 3L31 15h6l-2 7 10-12h-6z`],
    "gem.Intimidate": ["M9 14l-5-7M9 34l-5 7M32 16q10 8 0 16M39 9q15 15 0 30M4 18l15-8 8 6-8 8 8 8-8 6L4 30", "M4 19l11 2-6 5zM19 24h9l-6 5z"],
    "gem.AncestralCry": ["M14 11l10-8 10 8v17L24 44 14 28zM9 18q-8 6 0 12M5 13Q-3 24 5 35M39 18q8 6 0 12M43 13q8 11 0 22", "M16 15l6 3v6l-6-3zM32 15l-6 3v6l6-3zM24 24l4 5-4 9-4-9z"],

    // 전령·깃발·정신력 예약
    "gem.HeraldOfBlood": [`${FLAG}M23 37h5M40 37h5M34 26v-3M24 28l4 2M44 28l-4 2`, "M34 26q-8 10-7 14a7 7 0 0 0 14 0q1-4-7-14z"],
    "gem.Berserk": ["M4 5l15 10 5-5 5 5L44 5l-4 17-4 12-12 10-12-10-4-12zM15 31l9-4 9 4M19 30v6M29 30v6", "M10 16l12 4-4 5-5-2zM38 16l-12 4 4 5 5-2z"],
    "gem.Blasphemy": ["M7 12q17-15 34 0M14 13l10 9 10-9M24 22v22M14 31h20M3 21q4 14 13 18M45 21q-4 14-13 18", "M24 4l-6 5 6 7 6-7z"],
    "gem.ManaRemnants": ["M15 37q9 7 18 0M7 27q0 18 17 18M39 26q0 6-3 8M15 24l9-18 9 18-9 8z", "M7 8l5 8-5 6-5-6zM40 4l5 9-5 7-5-7zM24 17l-4 8 4 3 4-3z"],
    "gem.ScavengedPlating": ["M5 14l11-8 8 5 8-5 11 8-5 11-7-3M10 25L5 14M11 22v16l13 6 13-6V22M11 29l13 6 13-6M24 35v9", "M14 15l10 4 10-4-3 10-7 4-7-4z"],
    "gem.WitheringPresence": ["M25 44V22q0-11 11-14M23 32Q6 28 7 12M7 37Q0 30 4 23M41 35q6-11 0-18", "M24 29C13 29 6 19 7 9q16 2 17 20zM26 35q1-11 13-11-3 13-13 11zM26 16Q23 3 35 3q0 9-9 13z"],
    "gem.OverwhelmingPresence": ["M5 6l6 12L24 6l13 12 6-12-3 20H8zM8 32h32M3 39h12M33 39h12M24 30v14M18 39l6 5 6-5", "M24 13l-6 6 6 5 6-5z"],
    "gem.EternalRage": ["M24 23C11 5 0 16 5 27c6 11 15-1 19-4 13-15 24-8 19 3-5 11-15 1-19-3M17 40q7 5 14 0", "M23 3l-5 11 7-3 1 8 7-13-7 3zM22 30l5 9h-7z"],
    "gem.Convalescence": ["M5 24q0 15 19 20 19-5 19-20M5 21L24 4l19 17M12 33l12 5 12-5", "M20 14h8v6h6v7h-6v6h-8v-6h-6v-7h6z"],
    "gem.DefianceBanner": ["M9 44V4h31v32l-15-6-16 6M4 44h11M15 10l10 3 9-3v8q0 6-9 10-10-4-10-10z", "M25 14l4 4-4 6-4-6z"],
    "gem.DreadBanner": ["M8 44V5h33v31l-7-5-5 8-6-9-9 6V5M3 44h10M20 17q0-7 8-7t8 7q0 4-4 6v4h-8v-4q-4-2-4-6z", `${o(24, 17, 2.5)}${o(32, 17, 2.5)}`],
    "gem.MagmaBarrier": ["M4 40v-9Q0 6 24 4q22 2 20 27v9M9 38V25Q9 11 24 10q15 1 15 15v13", "M23 14c-1 8-9 14-9 20a10 10 0 1 0 20 0l-3-9-4 5q3-9-4-16z"],
    "gem.ElementalConflux": ["M8 34Q2 19 14 11M34 11q13 10 6 23M18 41q6 4 13 0M24 17v9M24 26l-10 5M24 26l10 5M5 28l11 10M4 36l11-9M10 25v15", `M24 2l-6 9 6 7 6-7zM39 21l-9 13h6l-2 8 11-14h-7z${o(24, 25, 4)}`],
    "gem.GrimBargain": ["M5 13h38M24 6v35M15 43h18M10 14L3 29h14zM38 14l-7 15h14zM3 29q7 10 14 0M31 29q7 10 14 0", "M24 2l6 6-6 7-6-7z"],

    // 보조 젬. 맨 아래 네모는 등급을 나타낸다.
    "sup.Efficiency2": ["M5 30a19 19 0 1 1 38 0M7 18l6 2M14 8l4 5M25 4v6M38 12l-4 5M13 35h22", `${o(24, 26, 4)}M22 25l16-11-11 14z` + TIER_2],
    "sup.Rage3": ["M4 31L7 7l9 9L24 3l8 13 9-9 3 24-9 7H13zM13 31l4 3M35 31l-4 3", "M12 19l10 4-4 5-5-3zM36 19l-10 4 4 5 5-3z" + TIER_3],
    "sup.HarmonicRemnants2": ["M5 17q6-14 14-9M43 17Q37 3 29 8M5 27q6 14 14 9M43 27q-6 14-14 9M13 22h22", `M24 8l7 14-7 14-7-14z${o(9, 22, 4)}${o(39, 22, 4)}` + TIER_2],
    "sup.AbundantRemnants2": ["M6 25q18 24 36 0M5 17V7h10M33 7h10v10M24 5v10M19 10h10", "M12 13l6 8-6 8-6-8zM24 19l6 8-6 8-6-8zM36 13l6 8-6 8-6-8z" + TIER_2],
    "sup.AncestralCall2": ["M18 11l6-7 6 7v12l-6 11-6-11zM13 10l-8 5v11l7 9 5-5M35 10l8 5v11l-7 9-5-5M5 20l6 3M43 20l-6 3", "M20 14l4 3 4-3-4 10z" + TIER_2],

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

  // 이름만 있는 미리보기에서도 같은 문양을 쓴다. 식별자가 있으면 동명의 다른 젬으로 바꾸지 않는다.
  const byName = new Map();
  for (const [id, ko, en] of [
    ["gem.GasArrow", "가스 화살", "Gas Arrow"],
    ["gem.Barrage", "연발 사격", "Barrage"],
    ["gem.TornadoShot", "회오리 사격", "Tornado Shot"],
    ["gem.IceTippedArrows", "얼음촉 화살", "Ice-Tipped Arrows"],
    ["gem.OilGrenade", "기름 유탄", "Oil Grenade"],
    ["gem.IncendiaryShot", "소이 사격", "Incendiary Shot"],
    ["gem.ProjectedMirage", "투사된 신기루", "Projected Mirage"],
    ["gem.Shroud", "연막", "Shroud"],
    ["gem.Eclipse", "일식", "Eclipse"],
    ["gem.WhirlingBlades", "칼날 선회", "Whirling Blades"],
    ["gem.BladeOfNight", "밤의 칼날", "Blade of Night"],
    ["gem.ShadowAssault", "그림자 공격", "Shadow Assault"],
    ["gem.EtherealKnives", "천상의 단도", "Ethereal Knives"],
    ["gem.Pounce", "급습", "Pounce"],
    ["gem.RendingDash", "찢는 질주", "Rending Dash"],
    ["gem.ShockAndAwe", "충격과 경외", "Shock and Awe"],
    ["gem.SlicingWinds", "저미는 바람", "Slicing Winds"],
    ["gem.GladiatorsProwess", "검투사의 기량", "Gladiator's Prowess"],
    ["gem.EchoingStrikes", "메아리치는 타격", "Echoing Strikes"],
    ["gem.BladeConduit", "칼날 도관", "Blade Conduit"],
    ["gem.BladeVortex", "칼날 소용돌이", "Blade Vortex"],
    ["gem.BloodiedBlade", "피 묻은 칼날", "Bloodied Blade"],
    ["gem.ResonatingShield", "공명하는 방패", "Resonating Shield"],
    ["gem.ArmourBreaker", "방어구 파괴자", "Armour Breaker"],
    ["gem.LeapSlam", "도약 강타", "Leap Slam"],
    ["gem.Sunder", "산산조각", "Sunder"],
    ["gem.Earthshatter", "지면 분쇄", "Earthshatter"],
    ["gem.Earthrend", "대지 분리", "Earthrend"],
    ["gem.ForgeHammer", "대장간 망치", "Forge Hammer"],
    ["gem.Despair", "절망", "Despair"],
    ["gem.Tornado", "회오리", "Tornado"],
    ["gem.Comet", "혜성", "Comet"],
    ["gem.Contagion", "전염", "Contagion"],
    ["gem.Entangle", "얽어매기", "Entangle"],
    ["gem.OrbOfStorms", "폭풍 보주", "Orb of Storms"],
    ["gem.FrostWall", "서리 방벽", "Frost Wall"],
    ["gem.Thunderstorm", "뇌우", "Thunderstorm"],
    ["gem.LivingBomb", "살아있는 폭탄", "Living Bomb"],
    ["gem.Firestorm", "화염 폭풍", "Firestorm"],
    ["gem.ManaTempest", "마나 폭풍", "Mana Tempest"],
    ["gem.RavenousSwarm", "굶주린 무리", "Ravenous Swarm"],
    ["gem.PainOffering", "고통의 공물", "Pain Offering"],
    ["gem.SkeletalStormMage", "해골 폭풍 마법사", "Skeletal Storm Mage"],
    ["gem.Intimidate", "위협", "Intimidate"],
    ["gem.AncestralCry", "선대의 함성", "Ancestral Cry"],
    ["gem.HeraldOfBlood", "피의 전령", "Herald of Blood"],
    ["gem.Berserk", "광폭", "Berserk"],
    ["gem.Blasphemy", "신성 모독", "Blasphemy"],
    ["gem.ManaRemnants", "마나 잔류물", "Mana Remnants"],
    ["gem.ScavengedPlating", "주운 판금", "Scavenged Plating"],
    ["gem.WitheringPresence", "고사시키는 존재", "Withering Presence"],
    ["gem.OverwhelmingPresence", "압도적인 존재감", "Overwhelming Presence"],
    ["gem.EternalRage", "영원한 격노", "Eternal Rage"],
    ["gem.Convalescence", "요양", "Convalescence"],
    ["gem.DefianceBanner", "저항의 깃발", "Defiance Banner"],
    ["gem.DreadBanner", "공포의 깃발", "Dread Banner"],
    ["gem.MagmaBarrier", "마그마 장벽", "Magma Barrier"],
    ["gem.ElementalConflux", "원소 융합", "Elemental Conflux"],
    ["gem.GrimBargain", "음울한 협상", "Grim Bargain"],
    ["sup.Efficiency2", "효율 II", "Efficiency II"],
    ["sup.Rage3", "격노 III", "Rage III"],
    ["sup.HarmonicRemnants2", "조화로운 잔류물 II", "Harmonic Remnants II"],
    ["sup.AbundantRemnants2", "풍부한 잔류물 II", "Abundant Remnants II"],
    ["sup.AncestralCall2", "선대의 부름 II", "Ancestral Call II"],
  ]) {
    byName.set(ko, ART[id]);
    byName.set(en, ART[id]);
  }

  function artFor(gem, tone) {
    const id = gem.gemId || gem.contentId;
    if (Object.prototype.hasOwnProperty.call(ART, id)) return ART[id];
    if (!id && tone !== "native") {
      const named = byName.get(gem.nameKo) || byName.get(gem.name) || byName.get(gem.nameEn);
      if (named) return named;
    }
    if (tone === "native") {
      const tags = Array.isArray(gem.tags) ? gem.tags : typeof gem.tags === "string" ? gem.tags.split(/[,·\s]+/) : [];
      if (tags.includes("화염") || tags.includes("fire") || tags.includes("Fire")) return FIRE;
      if (tags.includes("냉기") || tags.includes("cold") || tags.includes("Cold")) return COLD;
      if (tags.includes("번개") || tags.includes("lightning") || tags.includes("Lightning")) return LIGHTNING;
    }
    return KIND[tone] || KIND.spell;
  }

  window.poeGemArt = {
    draw: (gem, tone, extraCls) => draw(artFor(gem, tone), `tone-${tone}${extraCls ? ` ${extraCls}` : ""}`),
    plus: (extraCls) => draw(PLUS, extraCls),
    has: (gemId) => Object.prototype.hasOwnProperty.call(ART, gemId)
  };
})();
