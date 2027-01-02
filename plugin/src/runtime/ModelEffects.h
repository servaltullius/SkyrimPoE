#pragma once

#include "core/Linger.h"

#include <cstdint>

// ESP 레코드 없이 NIF 모델을 게임 세계에 띄운다(엔진의 BSTempEffectParticle). 주 갱신 스레드에서만 부른다.
// 반경이 있는 모델은 반경 100으로 만들어 두고 scale = 반경 / 100으로 맞춘다(tools/vfx/build_vfx_nifs.py).
namespace SkyrimPoE::Runtime::ModelEffects
{
    inline constexpr const char* kRemnantFire = "SkyrimPoE\\vfx\\remnant_fire.nif";
    inline constexpr const char* kRemnantCold = "SkyrimPoE\\vfx\\remnant_cold.nif";
    inline constexpr const char* kRemnantLightning = "SkyrimPoE\\vfx\\remnant_lightning.nif";
    inline constexpr const char* kGroundIgnited = "SkyrimPoE\\vfx\\ground_ignited.nif";
    inline constexpr const char* kGroundChilled = "SkyrimPoE\\vfx\\ground_chilled.nif";
    inline constexpr const char* kSnapFire = "SkyrimPoE\\vfx\\snap_fire.nif";
    inline constexpr const char* kSnapCold = "SkyrimPoE\\vfx\\snap_cold.nif";
    inline constexpr const char* kSnapLightning = "SkyrimPoE\\vfx\\snap_lightning.nif";
    inline constexpr const char* kInfusedSpark = "SkyrimPoE\\vfx\\infused_spark.nif";
    inline constexpr const char* kInfusedBall = "SkyrimPoE\\vfx\\infused_ball.nif";
    inline constexpr const char* kLodgedDart = "SkyrimPoE\\vfx\\lodged_dart.nif";
    inline constexpr const char* kArrowRain = "SkyrimPoE\\vfx\\arrow_rain.nif";
    inline constexpr const char* kHailstorm = "SkyrimPoE\\vfx\\hailstorm.nif";
    inline constexpr const char* kArrowVolley = "SkyrimPoE\\vfx\\arrow_volley.nif";
    inline constexpr const char* kHailVolley = "SkyrimPoE\\vfx\\hail_volley.nif";
    inline constexpr const char* kSkyBolt = "SkyrimPoE\\vfx\\sky_bolt.nif";        // 줄기. 배율은 0.6~1
    inline constexpr const char* kBoltImpact = "SkyrimPoE\\vfx\\bolt_impact.nif";  // 착탄. 반경에 맞춘다
    inline constexpr const char* kPoisonBurst = "SkyrimPoE\\vfx\\poison_burst.nif";  // 맞은 자리. 배율은 0.6~1.4
    inline constexpr const char* kPoisonRing = "SkyrimPoE\\vfx\\poison_ring.nif";    // 그 아래 바닥. 반경에 맞춘다

    inline constexpr const char* kStormSpark = "SkyrimPoE\\vfx\\storm_spark.nif";    // 박힌 화살의 잔번개. 반복. 배율은 0.7~1
    inline constexpr const char* kStormCharge = "SkyrimPoE\\vfx\\storm_charge.nif";  // 번개 직전 0.95초. 커졌다가 끊긴다

    // 폭발 뒤에 남는 것. 모두 반경에 맞춘다. 길이는 core/Linger.h
    inline constexpr const char* kIceAfter = "SkyrimPoE\\vfx\\ice_after.nif";        // 바닥의 서리와 얼음 가시, 눈
    inline constexpr const char* kFireSmoke = "SkyrimPoE\\vfx\\fire_smoke.nif";      // 터진 자리의 연기와 튀는 불씨
    inline constexpr const char* kFireEmbers = "SkyrimPoE\\vfx\\fire_embers.nif";    // 그 아래 바닥에서 타는 불씨
    inline constexpr const char* kFireballEmbers = "SkyrimPoE\\vfx\\fireball_embers.nif";
    inline constexpr const char* kFrostAfter = "SkyrimPoE\\vfx\\frost_after.nif";    // 터진 자리의 찬 구름과 눈
    inline constexpr const char* kSlamAfter = "SkyrimPoE\\vfx\\slam_after.nif";      // 갈라진 바닥과 흙덩이, 먼지
    inline constexpr const char* kStormScar = "SkyrimPoE\\vfx\\storm_scar.nif";      // 번개가 바닥에 태운 자국
    inline constexpr const char* kHeraldIce = "SkyrimPoE\\vfx\\herald_ice.nif";      // 부서진 시체 자리의 얼음 조각, 눈, 낮은 김
    inline constexpr const char* kHeraldAsh = "SkyrimPoE\\vfx\\herald_ash.nif";      // 타 버린 시체 자리의 재와 불씨
    inline constexpr const char* kPlagueStream = "SkyrimPoE\\vfx\\plague_stream.nif";  // 독 줄기. +Y로 100 뻗는다. 배율은 거리 / 100
    inline constexpr const char* kPlagueSplash = "SkyrimPoE\\vfx\\plague_splash.nif";  // 줄기가 닿은 몸. 가슴. 배율은 액터 크기

    // 켜 두는 버프. 몸에서 나는 것은 배율이 액터 크기다. 길이는 core/BuffShow.h
    inline constexpr const char* kAuraOn[] = {  // 켰을 때. 발밑. Core::AuraTint 순서
        "SkyrimPoE\\vfx\\aura_silver.nif", "SkyrimPoE\\vfx\\aura_blue.nif", "SkyrimPoE\\vfx\\aura_cold.nif",
        "SkyrimPoE\\vfx\\aura_fire.nif", "SkyrimPoE\\vfx\\aura_lightning.nif", "SkyrimPoE\\vfx\\aura_green.nif",
        "SkyrimPoE\\vfx\\aura_plague.nif", "SkyrimPoE\\vfx\\aura_gold.nif", "SkyrimPoE\\vfx\\aura_elemental.nif",
        "SkyrimPoE\\vfx\\aura_blood.nif",
    };
    inline constexpr const char* kMetaFlash = "SkyrimPoE\\vfx\\meta_flash.nif";        // 저절로 나가는 주문. 가슴
    inline constexpr const char* kIronShards = "SkyrimPoE\\vfx\\iron_shards.nif";      // 몸을 도는 강철 파편. 반복. 발밑
    inline constexpr const char* kIronNova = "SkyrimPoE\\vfx\\iron_nova.nif";          // 그 파편의 방출. 반경에 맞춘다
    inline constexpr const char* kArcticShards = "SkyrimPoE\\vfx\\arctic_shards.nif";  // 몸을 도는 얼음. 반복. 발밑
    inline constexpr const char* kArcticBurst = "SkyrimPoE\\vfx\\arctic_burst.nif";    // 때린 적에게 돋는 얼음. 가슴, +Y가 적
    inline constexpr const char* kRenewal = "SkyrimPoE\\vfx\\renewal.nif";             // 주기 회복. 발밑

    // 회오리바람. 모두 반경에 맞춘다. 궤적은 칼 높이에 두고 +X가 칼끝이다. 원소 궤적은 강철 궤적을 대신한다.
    // 끝에 붙은 End는 회전이 끝날 때 사라지는 한 번짜리다. 길이는 core/CycloneShow.h
    inline constexpr const char* kCycloneWind = "SkyrimPoE\\vfx\\cyclone_wind.nif";  // 발밑
    inline constexpr const char* kCycloneWindEnd = "SkyrimPoE\\vfx\\cyclone_wind_end.nif";
    // 칼 뒤의 궤적. 몸 뒤에 세운 띠는 1인칭에서 벽처럼 보여, 1인칭에는 눈 아래에 누운 것을 쓴다.
    struct TrailModel
    {
        const char* turning;
        const char* ending;
        const char* lowTurning;
        const char* lowEnding;
    };
    inline constexpr TrailModel kCycloneSteel{ "SkyrimPoE\\vfx\\cyclone_steel.nif", "SkyrimPoE\\vfx\\cyclone_steel_end.nif", "SkyrimPoE\\vfx\\cyclone_steel_low.nif", "SkyrimPoE\\vfx\\cyclone_steel_low_end.nif" };
    inline constexpr TrailModel kCycloneFire{ "SkyrimPoE\\vfx\\cyclone_fire.nif", "SkyrimPoE\\vfx\\cyclone_fire_end.nif", "SkyrimPoE\\vfx\\cyclone_fire_low.nif", "SkyrimPoE\\vfx\\cyclone_fire_low_end.nif" };
    inline constexpr TrailModel kCycloneCold{ "SkyrimPoE\\vfx\\cyclone_cold.nif", "SkyrimPoE\\vfx\\cyclone_cold_end.nif", "SkyrimPoE\\vfx\\cyclone_cold_low.nif", "SkyrimPoE\\vfx\\cyclone_cold_low_end.nif" };
    inline constexpr TrailModel kCycloneLightning{ "SkyrimPoE\\vfx\\cyclone_lightning.nif", "SkyrimPoE\\vfx\\cyclone_lightning_end.nif", "SkyrimPoE\\vfx\\cyclone_lightning_low.nif", "SkyrimPoE\\vfx\\cyclone_lightning_low_end.nif" };

    // 포효 키로 쓰는 스킬과 새 석궁 젬(결정 549)
    // 깃발 하나의 모델 셋. 천과 문양과 빛이 깃발마다 다르다.
    struct BannerModel
    {
        const char* plant;   // 꽂는 순간의 물결. 반경에 맞춘다
        const char* pole;    // 서 있는 깃발. 반복. 발밑
        const char* ground;  // 범위를 알리는 바닥. 반복. 반경에 맞춘다
    };
    inline constexpr std::array<BannerModel, 3> kBanners{ {
        { "SkyrimPoE\\vfx\\banner_plant.nif", "SkyrimPoE\\vfx\\banner_pole.nif", "SkyrimPoE\\vfx\\banner_ground.nif" },                             // 전쟁
        { "SkyrimPoE\\vfx\\banner_plant_defiance.nif", "SkyrimPoE\\vfx\\banner_pole_defiance.nif", "SkyrimPoE\\vfx\\banner_ground_defiance.nif" },  // 저항
        { "SkyrimPoE\\vfx\\banner_plant_dread.nif", "SkyrimPoE\\vfx\\banner_pole_dread.nif", "SkyrimPoE\\vfx\\banner_ground_dread.nif" },           // 공포
    } };
    inline constexpr const char* kMarkSigil = "SkyrimPoE\\vfx\\mark_sigil.nif";        // 머리 위 징표. 반복
    inline constexpr const char* kMarkBurst = "SkyrimPoE\\vfx\\mark_burst.nif";        // 징표의 발동. 가슴
    inline constexpr const char* kOfferingRaise = "SkyrimPoE\\vfx\\offering_raise.nif";  // 말뚝이 솟는 순간. 발밑
    inline constexpr const char* kForgeHammer = "SkyrimPoE\\vfx\\forge_hammer.nif";
    inline constexpr const char* kEarthenPillar = "SkyrimPoE\\vfx\\earthen_pillar.nif";
    inline constexpr const char* kRavenousSwarm = "SkyrimPoE\\vfx\\ravenous_swarm.nif";  // 무리 중심. 지면 +55
    inline constexpr const char* kSkeletalStormMage = "SkyrimPoE\\vfx\\skeletal_storm_mage.nif";
    inline constexpr const char* kPounceWolf = "SkyrimPoE\\vfx\\pounce_wolf.nif";
    inline constexpr const char* kPounceSpirit = "SkyrimPoE\\vfx\\pounce_spirit.nif";  // 급습하는 플레이어를 앞서 뛰는 늑대의 혼. 반복. 발밑, +Y가 앞
    inline constexpr const char* kWolfRise = "SkyrimPoE\\vfx\\wolf_rise.nif";  // 늑대가 나타나는 자리. 발밑
    inline constexpr const char* kPainOfferingSpike = "SkyrimPoE\\vfx\\pain_offering_spike.nif";
    inline constexpr const char* kOfferingSpike = "SkyrimPoE\\vfx\\offering_spike.nif";  // 서 있는 말뚝. 반복. 발밑
    inline constexpr const char* kOfferingBreak = "SkyrimPoE\\vfx\\offering_break.nif";  // 말뚝이 부서질 때. 발밑
    inline constexpr const char* kOfferingAura = "SkyrimPoE\\vfx\\offering_aura.nif";    // 공물의 버프. 반복. 플레이어의 발밑
    inline constexpr const char* kTailwind = "SkyrimPoE\\vfx\\tailwind.nif";            // 순풍을 얻을 때. 발밑
    inline constexpr const char* kFragmentShot = "SkyrimPoE\\vfx\\fragment_shot.nif";    // 총구에서 퍼지는 쇳조각. +Y가 앞
    inline constexpr const char* kFragmentShatter = "SkyrimPoE\\vfx\\fragment_shatter.nif";  // 동결을 깨는 얼음 파편. 반경에 맞춘다

    // 많이 쓰는 새 스킬의 전용 연출(결정 581). 한 번짜리의 길이는 core/BuffShow.h
    inline constexpr const char* kEviscerate = "SkyrimPoE\\vfx\\eviscerate.nif";  // 내장 적출에서 날이 지나간 길. 가슴, +Y가 적. up으로 자세마다 기울기를 맞춘다
    inline constexpr const char* kEngageRiposte = "SkyrimPoE\\vfx\\engage_riposte.nif";  // 교전의 반격 폭발. 가슴. 반경에 맞춘다
    inline constexpr const char* kSandDisc = "SkyrimPoE\\vfx\\sand_disc.nif";  // 모래돌풍. 반복. 발밑. 반경에 맞춘다
    inline constexpr const char* kSandBurst = "SkyrimPoE\\vfx\\sand_burst.nif";  // 모래돌풍의 시작. 발밑. 반경에 맞춘다
    inline constexpr const char* kShockAwe = "SkyrimPoE\\vfx\\shock_awe.nif";  // 충격과 경외를 켤 때. 가슴
    inline constexpr const char* kRendDash = "SkyrimPoE\\vfx\\rend_dash.nif";  // 찢는 질주가 지나간 길. 가슴 높이 한가운데, +Y로 200
    inline constexpr const char* kHeraldBlood = "SkyrimPoE\\vfx\\herald_blood.nif";  // 터진 시체의 피. 발밑. 반경에 맞춘다
    inline constexpr const char* kSmokeScreen = "SkyrimPoE\\vfx\\smoke_screen.nif";  // 연막. 발밑. 반경에 맞춘다
    inline constexpr const char* kSmokeCloak = "SkyrimPoE\\vfx\\smoke_cloak.nif";  // 숨은 동안 몸을 감는 연기. 반복. 발밑
    inline constexpr const char* kEclipseOn = "SkyrimPoE\\vfx\\eclipse_on.nif";  // 일식을 켤 때. 발밑
    inline constexpr const char* kEclipseSun = "SkyrimPoE\\vfx\\eclipse_sun.nif";  // 일식 동안 머리 위의 검은 해. 반복. 발밑
    inline constexpr const char* kWhirlingDaggers = "SkyrimPoE\\vfx\\whirling_daggers.nif";  // 칼날 선회. 반복, 0.36초에 한 바퀴. 몸 가운데
    inline constexpr const char* kDaggerDash = "SkyrimPoE\\vfx\\dagger_dash.nif";  // 단검 돌진. 몸 가운데, +Y가 앞
    inline constexpr const char* kLeapLaunch = "SkyrimPoE\\vfx\\leap_launch.nif";  // 도약 강타의 이륙. 발밑
    inline constexpr const char* kLeapLand = "SkyrimPoE\\vfx\\leap_land.nif";  // 도약 강타의 착지. 발밑. 반경에 맞춘다
    inline constexpr const char* kIntimidate = "SkyrimPoE\\vfx\\intimidate.nif";  // 위협 함성. 발밑. 반경에 맞춘다
    inline constexpr const char* kBarrageReady = "SkyrimPoE\\vfx\\barrage_ready.nif";  // 연발 사격의 준비. 가슴, +Y가 앞
    inline constexpr const char* kGasCloud = "SkyrimPoE\\vfx\\gas_cloud.nif";  // 가스 구름. 반복. 바닥. 반경에 맞춘다
    inline constexpr const char* kGasBurst = "SkyrimPoE\\vfx\\gas_burst.nif";  // 가스 폭발. 바닥. 반경에 맞춘다
    inline constexpr const char* kSnipeReady = "SkyrimPoE\\vfx\\snipe_ready.nif";  // 저격을 끝까지 당겼을 때. 가슴, +Y가 앞
    inline constexpr const char* kSnipeBurst = "SkyrimPoE\\vfx\\snipe_burst.nif";  // 저격이 꽂힌 자리. 적중점, +Y가 나아가던 쪽. 반경에 맞춘다
    inline constexpr const char* kIceMark = "SkyrimPoE\\vfx\\ice_mark.nif";  // 동결의 징표. 반복. 머리 위
    inline constexpr const char* kIceMarkBurst = "SkyrimPoE\\vfx\\ice_mark_burst.nif";  // 동결의 징표가 발동할 때. 가슴
    inline constexpr const char* kFrostBomb = "SkyrimPoE\\vfx\\frost_bomb.nif";  // 놓인 서리 폭탄. 반복. 바닥
    inline constexpr const char* kFrostPulse = "SkyrimPoE\\vfx\\frost_pulse.nif";  // 서리 폭탄의 맥동. 바닥. 반경에 맞춘다
    inline constexpr const char* kFrostBombBurst = "SkyrimPoE\\vfx\\frost_bomb_burst.nif";  // 서리 폭탄의 폭발. 바닥. 반경에 맞춘다
    inline constexpr const char* kWeaknessCircle = "SkyrimPoE\\vfx\\weakness_circle.nif";  // 원소 약화의 저주 영역. 반복. 바닥. 반경에 맞춘다
    inline constexpr const char* kDespairCircle = "SkyrimPoE\\vfx\\despair_circle.nif";  // 절망의 저주 영역. 반복. 바닥. 반경에 맞춘다
    inline constexpr const char* kWeaknessHit = "SkyrimPoE\\vfx\\weakness_hit.nif";  // 원소 약화에 걸린 적. 가슴
    inline constexpr const char* kDespairHit = "SkyrimPoE\\vfx\\despair_hit.nif";  // 절망에 걸린 적. 가슴
    inline constexpr const char* kWindDance = "SkyrimPoE\\vfx\\wind_dance.nif";  // 바람의 무희 돌풍. 발밑. 반경에 맞춘다
    inline constexpr const char* kGhostDance = "SkyrimPoE\\vfx\\ghost_dance.nif";  // 혼의 춤이 보호막을 채울 때. 발밑


    // 원작과 대조해 새로 그린 원소 주문. 여러 세대의 젬이 함께 쓴다.
    inline constexpr const char* kArcBolt[] = {  // 한 점에서 다른 점으로 뻗는 번개. +Y로 200. 같은 모양이 겹치지 않게 번갈아 쓴다
        "SkyrimPoE\\vfx\\arc_bolt.nif", "SkyrimPoE\\vfx\\arc_bolt_b.nif", "SkyrimPoE\\vfx\\arc_bolt_c.nif",
    };
    inline constexpr const char* kArcHit = "SkyrimPoE\\vfx\\arc_hit.nif";          // 그 번개를 맞은 몸. 가슴. 배율은 액터 크기
    inline constexpr const char* kFrostCrust = "SkyrimPoE\\vfx\\frost_crust.nif";  // 냉기에 맞은 적의 발밑이 얼고 얼음판이 깨져 들린다. 바닥, +Y가 날아온 방향. 반경에 맞춘다
    inline constexpr const char* kIceRubble = "SkyrimPoE\\vfx\\ice_rubble.nif";  // 얼어 있던 적이 깨지며 떨어지는 얼음덩어리. 바닥. 반경에 맞춘다
    inline constexpr const char* kDartPuff = "SkyrimPoE\\vfx\\dart_puff.nif";  // 냉기 투사체가 몸에 맞은 자리. +Y가 날아온 방향
    inline constexpr const char* kWallBreak = "SkyrimPoE\\vfx\\wall_break.nif";  // 서리 방벽 한 칸이 무너진다. 바닥, +Y가 벽의 앞
    inline constexpr const char* kFrostBurst = "SkyrimPoE\\vfx\\frost_burst.nif";  // 서리 구체의 폭발. 맞은 자리. 반경에 맞춘다

    // 다른 스킬의 모델을 빌려 쓰던 스킬의 제 모양(결정 581). 따로 적지 않은 것은 바닥이 기준이고 반경에 맞춘다
    inline constexpr const char* kCometFall = "SkyrimPoE\\vfx\\comet_fall.nif";  // 떨어지는 혜성. 반복. 아래 끝. 꼬리는 위로 선다
    inline constexpr const char* kCometFallFire = "SkyrimPoE\\vfx\\comet_fall_fire.nif";  // 화염 주입을 소모한 혜성
    inline constexpr const char* kCometBurst = "SkyrimPoE\\vfx\\comet_burst.nif";
    inline constexpr const char* kCometSurge = "SkyrimPoE\\vfx\\comet_surge.nif";  // 혜성을 준비하는 동안 시전자에게 밀려드는 냉기. 발밑
    inline constexpr const char* kCometCharge = "SkyrimPoE\\vfx\\comet_charge.nif";  // 준비하는 동안 손에 모이는 냉기. 런타임이 키운다
    inline constexpr const char* kCometHand = "SkyrimPoE\\vfx\\comet_hand.nif";  // 혜성을 부르는 순간. 손, +Y가 앞
    inline constexpr const char* kStormOrb = "SkyrimPoE\\vfx\\storm_orb.nif";  // 떠 있는 폭풍 보주. 반복. 한가운데. 배율은 액터 크기
    inline constexpr const char* kStormGround = "SkyrimPoE\\vfx\\storm_ground.nif";  // 번개가 흐르는 바닥. 반복
    inline constexpr const char* kIceWall[] = {  // 얼음벽 한 토막. 반복. 너비 72, +Y가 벽의 앞
        "SkyrimPoE\\vfx\\ice_wall_a.nif", "SkyrimPoE\\vfx\\ice_wall_b.nif", "SkyrimPoE\\vfx\\ice_wall_c.nif",
    };
    inline constexpr const char* kVine = "SkyrimPoE\\vfx\\vine.nif";  // 바닥을 기는 덩굴 한 토막. 반복. +Y로 100
    inline constexpr const char* kVineBind[]{ "SkyrimPoE\\vfx\\vine_bind.nif", "SkyrimPoE\\vfx\\vine_bind_b.nif", "SkyrimPoE\\vfx\\vine_bind_c.nif" };  // 몸을 감은 덩굴. 반복. 발밑. 배율은 액터 크기
    inline constexpr const char* kRainfall = "SkyrimPoE\\vfx\\rainfall.nif";  // 폭우. 반복
    inline constexpr const char* kFireStreak = "SkyrimPoE\\vfx\\fire_streak.nif";  // 하늘에서 내리꽂힌 불줄기. 끝점. +X 위쪽에서 온다
    inline constexpr const char* kFrostStreak = "SkyrimPoE\\vfx\\frost_streak.nif";
    inline constexpr const char* kTornado = "SkyrimPoE\\vfx\\tornado.nif";  // 회오리. 반복
    inline constexpr const char* kTornadoFire = "SkyrimPoE\\vfx\\tornado_fire.nif";  // 불타는 지면을 삼킨 회오리에 덧입힌다
    inline constexpr const char* kTornadoCold = "SkyrimPoE\\vfx\\tornado_cold.nif";  // 냉각 지면을 삼킨 회오리에 덧입힌다
    inline constexpr const char* kManaTempest = "SkyrimPoE\\vfx\\mana_tempest.nif";  // 마나 폭풍의 먹구름. 반복
    inline constexpr const char* kContagion = "SkyrimPoE\\vfx\\contagion.nif";  // 전염에 걸린 몸. 반복. 발밑. 배율은 액터 크기
    inline constexpr const char* kConfluxFire = "SkyrimPoE\\vfx\\conflux_fire.nif";  // 원소 융합이 지금 키우는 원소. 반복. 허리
    inline constexpr const char* kConfluxCold = "SkyrimPoE\\vfx\\conflux_cold.nif";
    inline constexpr const char* kConfluxLightning = "SkyrimPoE\\vfx\\conflux_lightning.nif";
    inline constexpr const char* kRendBlades = "SkyrimPoE\\vfx\\rend_blades.nif";  // 대지 분리의 분출
    inline constexpr const char* kRendCrack = "SkyrimPoE\\vfx\\rend_crack.nif";  // 대지 분리가 가른 틈 한 토막. +Y로 100
    inline constexpr const char* kBuriedBlade = "SkyrimPoE\\vfx\\buried_blade.nif";  // 땅에 박힌 칼날. 반복. 높이 150
    inline constexpr const char* kEarthBurst = "SkyrimPoE\\vfx\\earth_burst.nif";  // 땅을 부수며 나아가는 충격
    inline constexpr const char* kShockRing = "SkyrimPoE\\vfx\\shock_ring.nif";  // 퍼져 나가는 충격파
    inline constexpr const char* kFireCry = "SkyrimPoE\\vfx\\fire_cry.nif";  // 불타는 함성
    inline constexpr const char* kEmberRock = "SkyrimPoE\\vfx\\ember_rock.nif";  // 날아가는 불덩이. 반복. 한가운데. 너비 20
    inline constexpr const char* kSnipeDraw = "SkyrimPoE\\vfx\\snipe_draw.nif";  // 저격을 당기는 동안 도는 바람. 반복. 가슴
    inline constexpr const char* kArmourShatter = "SkyrimPoE\\vfx\\armour_shatter.nif";  // 방어구가 완전히 부서진 몸. 가슴
    inline constexpr const char* kBreakerHit = "SkyrimPoE\\vfx\\breaker_hit.nif";  // 방어구 파괴자가 때린 몸. 가슴, +Y가 때린 쪽

    // 조건이 맞을 때만 나는 연출(결정 581). 한 번짜리의 길이는 core/BuffShow.h
    inline constexpr const char* kEvisOpen = "SkyrimPoE\\vfx\\evis_open.nif";  // 내장 적출의 첫 타격. 가슴, +Y가 적
    inline constexpr const char* kEvisMark = "SkyrimPoE\\vfx\\evis_mark.nif";  // 내장 적출에 베인 자리. 적의 살갗, +Y가 벤 쪽. up은 날이 지나간 길과 같다
    inline constexpr const char* kEvisGlint = "SkyrimPoE\\vfx\\evis_glint.nif";  // 칼날의 번쩍임. 날 위
    inline constexpr const char* kEvisFinish = "SkyrimPoE\\vfx\\evis_finish.nif";  // 내장 적출의 연타로 죽은 적. 가슴
    inline constexpr const char* kEvisPool = "SkyrimPoE\\vfx\\evis_pool.nif";  // 그 적의 발밑에 고이는 피. 바닥, +Y가 벤 쪽
    inline constexpr const char* kEvisGore = "SkyrimPoE\\vfx\\evis_gore.nif";  // 벨 때마다 뿜는 피. 적의 살갗, +Y가 벤 쪽. up은 날이 지나간 길과 같다
    inline constexpr const char* kEvisBloom = "SkyrimPoE\\vfx\\evis_bloom.nif";  // 검을 뿌리는 순간 벤 적의 상처가 한꺼번에 터지는 피. 가슴, +Y가 바깥
    inline constexpr const char* kEvisDash = "SkyrimPoE\\vfx\\evis_dash.nif";  // 연타 사이에 적에게서 적으로 옮겨 간 자취. +Y로 200
    inline constexpr const char* kEvisDust = "SkyrimPoE\\vfx\\evis_dust.nif";  // 연타의 시작과 끝에 이는 먼지. 발밑, +Y가 앞
    inline constexpr const char* kEvisStep = "SkyrimPoE\\vfx\\evis_step.nif";  // 연타로 자리를 옮길 때 떠난 자리에 남는 몸의 빛. 발밑, +Y가 간 쪽
    inline constexpr const char* kEvisBurst = "SkyrimPoE\\vfx\\evis_burst.nif";  // 연타를 다 마치고 검을 뿌릴 때 터지는 빛. 발밑, +Y가 앞
    // 연타로 자리를 옮길 때 떠난 자리에 남는 몸의 잔상. 한 손, 쌍수, 양손마다 베는 자세 넷. 발밑, +Y가 벤 쪽
    inline constexpr const char* kEvisGhost[3][4] = {
        { "SkyrimPoE\\vfx\\evis_ghost_one_0.nif", "SkyrimPoE\\vfx\\evis_ghost_one_1.nif", "SkyrimPoE\\vfx\\evis_ghost_one_2.nif", "SkyrimPoE\\vfx\\evis_ghost_one_3.nif" },
        { "SkyrimPoE\\vfx\\evis_ghost_dual_0.nif", "SkyrimPoE\\vfx\\evis_ghost_dual_1.nif", "SkyrimPoE\\vfx\\evis_ghost_dual_2.nif", "SkyrimPoE\\vfx\\evis_ghost_dual_3.nif" },
        { "SkyrimPoE\\vfx\\evis_ghost_two_0.nif", "SkyrimPoE\\vfx\\evis_ghost_two_1.nif", "SkyrimPoE\\vfx\\evis_ghost_two_2.nif", "SkyrimPoE\\vfx\\evis_ghost_two_3.nif" }
    };
    inline constexpr const char* kEvisZone = "SkyrimPoE\\vfx\\evis_zone.nif";  // 연타가 닿는 범위. 반복. 바닥. 반경에 맞춘다
    inline constexpr const char* kSpend[] = {  // 충전과 주입을 써 버린 순간. 플레이어의 가슴. SkillCues::Spent 순서
        "SkyrimPoE\\vfx\\spend_frenzy.nif", "SkyrimPoE\\vfx\\spend_endurance.nif", "SkyrimPoE\\vfx\\spend_power.nif",
        "SkyrimPoE\\vfx\\spend_fire.nif", "SkyrimPoE\\vfx\\spend_cold.nif", "SkyrimPoE\\vfx\\spend_lightning.nif",
    };
    inline constexpr const char* kGloryReady = "SkyrimPoE\\vfx\\glory_ready.nif";  // 영광이 가득 찼을 때. 발밑
    inline constexpr const char* kSignParry = "SkyrimPoE\\vfx\\sign_parry.nif";  // 머리 위 표식. 반복. 흘려보낸 적, 반격할 수 있다
    inline constexpr const char* kSignCull = "SkyrimPoE\\vfx\\sign_cull.nif";  // 처형할 수 있는 적
    inline constexpr const char* kSignSense = "SkyrimPoE\\vfx\\sign_sense.nif";  // 숨은 플레이어를 알아채는 적
    inline constexpr const char* kSignGrasp = "SkyrimPoE\\vfx\\sign_grasp.nif";  // 어둠의 장악에 걸린 적
    inline constexpr const char* kSignPrey = "SkyrimPoE\\vfx\\sign_prey.nif";  // 급습의 표적
    inline constexpr const char* kShadowSlash = "SkyrimPoE\\vfx\\shadow_slash.nif";  // 숨었다가 벤 단검. 허리, +Y가 앞. 반경에 맞춘다
    inline constexpr const char* kEchoSlash = "SkyrimPoE\\vfx\\echo_slash.nif";  // 메아리치는 타격. 허리, +Y가 앞. 반경에 맞춘다
    inline constexpr const char* kArcSurge[] = {  // 번개 주입을 쓴 연쇄 번개. +Y로 200
        "SkyrimPoE\\vfx\\arc_surge_a.nif", "SkyrimPoE\\vfx\\arc_surge_b.nif",
    };
    inline constexpr const char* kRemnantMana = "SkyrimPoE\\vfx\\remnant_mana.nif";  // 마나 잔류물. 반복
    inline constexpr const char* kRemnantNight = "SkyrimPoE\\vfx\\remnant_night.nif";  // 밤의 칼날이 남긴 잔류물. 반복
    inline constexpr const char* kScrapPlates = "SkyrimPoE\\vfx\\scrap_plates.nif";  // 주운 판금이 몸을 돈다. 반복. 발밑
    inline constexpr const char* kRageAura = "SkyrimPoE\\vfx\\rage_aura.nif";  // 격노가 쌓인 몸, 고통의 공물이 키우는 소환수. 반복. 발밑
    inline constexpr const char* kAvatarFlame = "SkyrimPoE\\vfx\\avatar_flame.nif";  // 선대의 화신이 깃든 몸. 반복. 발밑
    inline constexpr const char* kAvatarRise = "SkyrimPoE\\vfx\\avatar_rise.nif";  // 화신이 깃드는 순간. 발밑
    inline constexpr const char* kEmberCoat = "SkyrimPoE\\vfx\\ember_coat.nif";  // 지옥불이 묻은 몸. 반복. 발밑
    inline constexpr const char* kDrenched = "SkyrimPoE\\vfx\\drenched.nif";  // 젖은 적. 반복. 발밑
    inline constexpr const char* kVineOver = "SkyrimPoE\\vfx\\vine_over.nif";  // 젖은 땅에서 더 자란 덩굴 한 토막. 반복. +Y로 100
    inline constexpr const char* kWindStage = "SkyrimPoE\\vfx\\wind_stage.nif";  // 바람의 무희 한 단계. 반복. 고리의 한가운데
    inline constexpr const char* kGhostStage = "SkyrimPoE\\vfx\\ghost_stage.nif";  // 혼의 춤에 모인 혼 하나. 반복. 도는 원의 한가운데
    inline constexpr const char* kLivingBomb = "SkyrimPoE\\vfx\\living_bomb.nif";  // 몸에 붙은 살아있는 폭탄. 반복. 가슴
    inline constexpr const char* kMirageArcher = "SkyrimPoE\\vfx\\mirage_archer.nif";  // 신기루 궁수의 몸과 활. 반복. 발밑, +Y가 겨누는 쪽
    inline constexpr const char* kMirageShot = "SkyrimPoE\\vfx\\mirage_shot.nif";  // 같은 자리에 겹치는 시위와 당기는 팔. 한 발마다 새로 튼다. 끝나면 당긴 채로 멈춘다
    inline constexpr const char* kOilPool = "SkyrimPoE\\vfx\\oil_pool.nif";  // 기름 웅덩이. 반복. 바닥. 반경에 맞춘다
    inline constexpr const char* kOilCoat = "SkyrimPoE\\vfx\\oil_coat.nif";  // 기름이 묻은 적. 반복. 발밑
    inline constexpr const char* kWhisperLink = "SkyrimPoE\\vfx\\whisper_link.nif";  // 저주받은 자의 속삭임에 묶인 두 몸. +Y로 200
    inline constexpr const char* kStanceRing = "SkyrimPoE\\vfx\\stance_ring.nif";  // 강철 준비 태세. 반복. 발밑
    inline constexpr const char* kStanceRingBlood = "SkyrimPoE\\vfx\\stance_ring_blood.nif";  // 피를 본 뒤의 준비 태세
    inline constexpr const char* kVortexBlade = "SkyrimPoE\\vfx\\vortex_blade.nif";  // 칼날 소용돌이에서 뽑아낸 칼날 하나. 반복. 칼의 한가운데, +Y가 나아가는 쪽
    inline constexpr const char* kKnifeShadow = "SkyrimPoE\\vfx\\knife_shadow.nif";  // 숨었다가 던진 칼. 반복. 칼의 한가운데, +Y가 나아가는 쪽
    // 맞은 자리. 전용 이펙트가 없는 스킬도 모두 쓴다. +Y가 맞은 몸이 밀리는 쪽이다. 고르는 규칙은 core/HitImpact.h
    inline constexpr const char* kHitCut = "SkyrimPoE\\vfx\\hit_cut.nif";      // 베인 살
    inline constexpr const char* kHitCrush = "SkyrimPoE\\vfx\\hit_crush.nif";  // 깨진 살
    inline constexpr const char* kHitHard = "SkyrimPoE\\vfx\\hit_hard.nif";    // 피가 없는 몸
    inline constexpr const char* kHitFire = "SkyrimPoE\\vfx\\hit_fire.nif";
    inline constexpr const char* kHitCold = "SkyrimPoE\\vfx\\hit_cold.nif";
    inline constexpr const char* kHitLightning = "SkyrimPoE\\vfx\\hit_lightning.nif";
    inline constexpr const char* kHitChaos = "SkyrimPoE\\vfx\\hit_chaos.nif";
    inline constexpr const char* kKnifeHit = "SkyrimPoE\\vfx\\knife_hit.nif";  // 던진 칼이 맞은 자리. +Y가 칼이 나아가던 쪽
    inline constexpr const char* kKnifeHitShadow = "SkyrimPoE\\vfx\\knife_hit_shadow.nif";  // 숨었다가 던진 칼이 맞은 자리
    inline constexpr const char* kKnifeThrow = "SkyrimPoE\\vfx\\knife_throw.nif";  // 칼을 던지는 팔. 가슴, +Y가 앞
    inline constexpr const char* kKnifeThrowShadow = "SkyrimPoE\\vfx\\knife_throw_shadow.nif";  // 숨었다가 칼을 던지는 팔
    inline constexpr const char* kShadowBurst = "SkyrimPoE\\vfx\\shadow_burst.nif";  // 모인 어둠이 터진다. 바닥. 반경에 맞춘다
    inline constexpr const char* kShadeRise = "SkyrimPoE\\vfx\\shade_rise.nif";  // 그림자가 그 자리에 선다. 발밑
    inline constexpr const char* kShadeDash = "SkyrimPoE\\vfx\\shade_dash.nif";  // 그림자가 베고 지나간다. 가슴 높이, +Y로 100 뻗는다. 배율은 거리 / 100
    inline constexpr const char* kBladeCut = "SkyrimPoE\\vfx\\blade_cut.nif";  // 검을 한 번 휘두른 궤적. 허리, +Y가 앞. 반경에 맞춘다
    inline constexpr const char* kDaggerCut = "SkyrimPoE\\vfx\\dagger_cut.nif";  // 단검을 한 번 휘두른 궤적
    inline constexpr const char* kDecayCoat = "SkyrimPoE\\vfx\\decay_coat.nif";  // 몸에 쌓이는 부패. 반복. 가슴
    inline constexpr const char* kFrostNock = "SkyrimPoE\\vfx\\frost_nock.nif";  // 얼음촉을 메기는 순간. 가슴, +Y가 앞
    inline constexpr const char* kArrowStreakLightning = "SkyrimPoE\\vfx\\arrow_streak_lightning.nif";  // 방금 지나간 화살의 자취. +Y로 100, 끝이 맞은 자리
    inline constexpr const char* kArrowStreakCold = "SkyrimPoE\\vfx\\arrow_streak_cold.nif";
    inline constexpr const char* kArrowStreakPoison = "SkyrimPoE\\vfx\\arrow_streak_poison.nif";
    inline constexpr const char* kBoltStreak = "SkyrimPoE\\vfx\\bolt_streak.nif";  // 쇠뇌 토템의 화살이 지나간 자취. +Y로 100, 끝이 맞은 자리
    inline constexpr const char* kBoltLaunch = "SkyrimPoE\\vfx\\bolt_launch.nif";  // 쇠뇌 토템이 쏘는 순간. +Y가 앞
    inline constexpr const char* kIcePuff = "SkyrimPoE\\vfx\\ice_puff.nif";  // 얼음 화살이 맞은 자리
    inline constexpr const char* kOilSplash = "SkyrimPoE\\vfx\\oil_splash.nif";  // 기름 유탄이 깨진 자리. 바닥. 반경에 맞춘다

    // 화염구가 터지는 모습 네 가지와 그 연기(연기의 길이는 core/Linger.h의 kFireSmokeSec). 부딪힌 자리. 반경에 맞춘다.
    // 차례로 쓰면 잇달아 터져도 앞의 것과 다르다. b와 d는 좌우를 뒤집은 것이라 a와 b, c와 d를 이웃에 두지 않는다.
    struct FireballBlast { const char* burst; const char* smoke; };
    inline constexpr FireballBlast kFireballBlasts[] = {
        { "SkyrimPoE\\vfx\\fireball_burst.nif", "SkyrimPoE\\vfx\\fireball_smoke.nif" },
        { "SkyrimPoE\\vfx\\fireball_burst_c.nif", "SkyrimPoE\\vfx\\fireball_smoke_c.nif" },
        { "SkyrimPoE\\vfx\\fireball_burst_b.nif", "SkyrimPoE\\vfx\\fireball_smoke_b.nif" },
        { "SkyrimPoE\\vfx\\fireball_burst_d.nif", "SkyrimPoE\\vfx\\fireball_smoke_d.nif" },
    };
    inline constexpr const char* kFireballHand = "SkyrimPoE\\vfx\\fireball_hand.nif";  // 화염구가 손을 떠나는 순간. 손, +Y가 앞
    inline constexpr const char* kFireballFeet = "SkyrimPoE\\vfx\\fireball_feet.nif";  // 준비를 시작할 때 시전자 발밑에서 솟는 불길
    inline constexpr const char* kFireballCharge = "SkyrimPoE\\vfx\\fireball_charge.nif";  // 준비하는 동안 손에 모이는 불. 런타임이 키운다
    inline constexpr const char* kFireboltHit = "SkyrimPoE\\vfx\\firebolt_hit.nif";  // 화염 화살이 맞은 자리
    inline constexpr const char* kFireballFizzle = "SkyrimPoE\\vfx\\fireball_fizzle.nif";  // 사거리 끝에서 꺼지는 화염구. +Y가 앞

    inline constexpr float kModelRadius = 100.0f;
    // 가슴에서 나는 모델과 소리의 높이. 발밑에서 잰다.
    [[nodiscard]] inline float ChestHeight(const RE::Actor& actor) { return 78.0f * actor.GetScale(); }
    // 적의 몸에 붙는 모델의 자리. 비틀거리거나 밀린 몸은 GetPosition()에서 40유닛 넘게 벗어나므로 보이는 몸통 뼈를 따른다.
    [[nodiscard]] RE::NiPoint3 BodyCenter(const RE::Actor& actor);
    // 그 몸통의 발밑
    [[nodiscard]] RE::NiPoint3 BodyFeet(const RE::Actor& actor);

    // 한 번 재생하고 사라지는 연출. 띄우지 못했으면 거짓이다.
    // forward는 모델의 +Y가 향할 방향이고 수평 성분만 쓴다. 길이가 없으면 돌리지 않는다.
    // up은 모델의 +Z가 향할 방향이다. 비탈에 눕힐 때만 준다. forward가 있어야 쓰인다.
    bool Play(const char* model, const RE::NiPoint3& at, float scale, float seconds, const RE::NiPoint3& forward = {},
        const Core::FloorNormal& up = {});
    // from에서 to로 뻗는 한 번짜리 연출. 모델은 +Y로 length만큼 길고, 그 축으로 roll만큼 돌린다.
    bool PlayAlong(const char* model, const RE::NiPoint3& from, const RE::NiPoint3& to, float length, float seconds, float roll);
    // 플레이어의 몸에서 나는 한 번짜리 연출. 끝날 때까지 몸을 따라간다. height는 발밑에서 잰 높이다.
    bool PlayOnPlayer(const char* model, float height, float scale, float seconds, const RE::NiPoint3& forward = {});
    void Update();

    enum class Owner : std::uint8_t { Remnant, Ground, Projectile, Lodged, StormSpark, StormCharge, IronWard, ArcticArmour, Cyclone, Banner, Mark, Offering, ElementalField, Crush, FieldSpell, Rally, Snipe, Retinue, ManaRemnant, Sign, Status, CastHand };
    // 이어지는 연출. 갱신마다 부르는 동안만 살아 있고 at을 따라 움직인다. 부르기를 멈추면 저절로 사라진다
    // (세이브를 불러와도 오래 남지 않는다). id는 같은 owner 안에서 겹치지 않아야 한다.
    // yaw는 모델을 세로축으로 돌리는 각도다(라디안, 위에서 볼 때 반시계 방향). up은 Play와 같다.
    void Hold(Owner owner, std::uint64_t id, const char* model, const RE::NiPoint3& at, float scale, float yaw = 0.0f,
        const Core::FloorNormal& up = {});
    // Hold로 이어지는 연출을 이번 화면의 자리로 옮긴다. 주 갱신은 동작보다 먼저라 그때 본 뼈는 앞 장의 자리다.
    // 빠른 손에 붙는 것은 그리기 직전에 다시 맞춘다(BodyBend::OnDraw). 이어지는 중이 아니면 아무 일도 하지 않는다.
    void MoveForDraw(Owner owner, std::uint64_t id, const RE::NiPoint3& at);
    // 이어지던 연출을 바로 끝낸다. 없으면 아무 일도 하지 않는다.
    void Drop(Owner owner, std::uint64_t id);
}
