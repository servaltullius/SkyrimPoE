#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace SkyrimPoE::Runtime::PopularShowcase
{
    // The offline trial replays the same loadouts as the in-game showcase.
    // Changing equipment starts a fresh setup. Reusing a slot replaces its gem.
    enum class Action : std::uint8_t
    {
        Spells, Bow, Crossbow, SwordPair, Sword, Dagger, Mace, Mages, Shield, Close, Far, Faint, Frail, Row,
        Reserve, Load, Press, Power, Cast, Arrow, Bolt, Strike, Heavy
    };

    // 조건이 맞을 때 달라지는 모습을 보려고 장면 앞에 갖춰 두는 것
    enum class Given : std::uint8_t
    {
        Nothing, Frenzy, FireInfusion, ColdInfusion, LightningInfusion, Burning, Shocked, BrokenArmour, Rain, Parried
    };

    struct Step
    {
        Action action;
        std::uint8_t slot{};
        std::string_view gem{}, title{};
        float seconds{};
        std::array<std::string_view, 3> supports{};
        std::string_view held{};
        Given given{};
        bool firstPerson{};  // 1인칭에서 시작한다
        bool guarded{};      // 적이 모두 막는다
        float ahead{};       // 이만큼 앞으로 나가서 쓴다. 다음에 적을 다시 세울 때 제자리로 돌아온다

        [[nodiscard]] constexpr bool Start() const noexcept { return action <= Action::Shield; }
        // 적을 다시 세우기만 하는 줄
        [[nodiscard]] constexpr bool Crowds() const noexcept
        {
            return action == Action::Close || action == Action::Far || action == Action::Faint || action == Action::Frail ||
                action == Action::Row;
        }
        [[nodiscard]] constexpr bool Installs() const noexcept { return !gem.empty() && action != Action::Press; }
        [[nodiscard]] constexpr bool UsesPower() const noexcept { return action == Action::Power || action == Action::Press; }
    };

    inline constexpr std::uint8_t kLevel = 14;
    inline constexpr std::uint8_t kShot = 8;
    inline constexpr std::uint8_t kBlade = 7;
    inline constexpr Step kSteps[] = {
        { Action::Dagger },
        { Action::Reserve, 1, "gem.GrimBargain", "음울한 협상 · 치명타로 어둠 재생" },
        { Action::Load, 2, "gem.Eclipse" },
        { Action::Power, 3, "gem.BladeOfNight", "밤의 칼날과 격노 III · 치명타로 어둠 재생", 2.4f, { "sup.Rage3" } },
        { Action::Press, 2, "gem.Eclipse", "일식 · 모은 어둠으로 시작", 0.6f },
        { Action::Power, 4, "gem.WhirlingBlades", "일식 중 칼날 선회 · 매복 투사체", 2.4f },
        { Action::Power, 3, "gem.Shroud", "연막 · 음영과 은신", 1.8f },
        { Action::Power, 7, "gem.ShadowAssault", "그림자 공격과 선대의 부름 II", 3.0f, { "sup.AncestralCall2" } },
        { Action::Power, 5, "gem.EtherealKnives", "천상의 단도 · 뒤로 뛰며 투척", 2.0f },
        { Action::Power, 6, "gem.BladeVortex", "칼날 소용돌이 · 집중 시작", 2.0f },
        { Action::Press, 6, "gem.BladeVortex", "칼날 소용돌이 · 집중 해제", 1.2f },

        { Action::SwordPair },
        { Action::Reserve, 1, "gem.Berserk", "광폭 · 타격으로 얻는 격노" },
        { Action::Reserve, 2, "gem.HeraldOfBlood", "피의 전령 · 출혈 조합" },
        { Action::Power, 3, "gem.SlicingWinds", "저미는 바람 · 격분 소모", 0.4f },
        { Action::Power, 4, "gem.EchoingStrikes", "메아리치는 타격 · 다음 타격 강화", 0.4f },
        { Action::Power, 5, "gem.BloodiedBlade", "피 묻은 칼날 · 쌍수 연속 공격", 2.1f, { "sup.Rage3" } },
        { Action::Power, 6, "gem.GladiatorsProwess", "검투사의 기량 · 양손 공격과 선대 타격", 2.3f, { "sup.AncestralCall2" } },
        { Action::Power, 7, "gem.RendingDash", "찢는 질주 · 혈액상실 소모", 2.3f },
        { Action::SwordPair },
        { Action::Reserve, 1, "gem.EternalRage", "영원한 격노 · 정신력 100 점유", 2.0f },
        { Action::Row },  // 앞으로 뻗는 균열과 솟는 칼날이 울타리에 묻히지 않는 쪽
        { Action::Power, 2, "gem.ShockAndAwe", "충격과 경외 · 번개 무기", 0.4f },
        { Action::Power, 3, "gem.Earthrend", "대지 분리 · 솟아나는 칼날", 3.0f },
        { Action::Power, 4, "gem.BladeConduit", "칼날 도관 · 번개 폭발", 2.3f },

        { Action::Spells },
        { Action::Reserve, 1, "gem.OverwhelmingPresence", "압도적인 존재감 · 주변 적 약화" },
        { Action::Reserve, 2, "gem.WitheringPresence", "고사시키는 존재 · 위축" },
        { Action::Cast, 0, "gem.Despair", "절망과 효율 II · 카오스 저항 감소", 2.1f, { "sup.Efficiency2" } },
        { Action::Cast, 0, "gem.Contagion", "전염 · 카오스 지속 피해", 2.2f },
        { Action::Reserve, 3, "gem.RavenousSwarm", "굶주린 무리 · 가까이 오는 적", 2.6f },
        { Action::Cast, 0, "gem.Entangle", "얽어매기 · 뿌리와 덩굴", 2.5f },
        { Action::Cast, 4, "gem.Tornado", "회오리 · 적 끌어당기기", 2.3f },
        { Action::Spells },
        { Action::Reserve, 1, "gem.Blasphemy", "신성 모독 · 절망을 오라로", 1.8f, {}, "gem.Despair" },
        { Action::Reserve, 2, "gem.ManaRemnants", "마나 잔류물 · 조화로운 잔류물 II와 풍부한 잔류물 II", 0.5f,
            { "sup.HarmonicRemnants2", "sup.AbundantRemnants2" } },
        { Action::Cast, 3, "gem.ManaTempest", "마나 폭풍 · 마나 소모 시작", 0.5f },
        { Action::Cast, 4, "gem.OrbOfStorms", "폭풍 보주 · 번개 연쇄", 1.2f },
        { Action::Cast, 0, "gem.Thunderstorm", "뇌우 · 보주 안에서 번개 시전", 2.5f },
        { Action::Spells },
        { Action::Reserve, 1, "gem.ElementalConflux", "원소 융합 · 시간에 따라 바뀌는 원소", 1.0f },
        { Action::Cast, 3, "gem.LivingBomb", "살아있는 폭탄 · 폭발의 씨앗", 0.5f },
        { Action::Cast, 0, "gem.Comet", "혜성 · 폭탄이 심긴 적", 2.2f },
        { Action::Cast, 4, "gem.FrostWall", "서리 방벽 · 얼음 결정", 0.7f },
        { Action::Cast, 0, "gem.Firestorm", "화염 폭풍 · 결정에 범위 피해", 3.2f },

        { Action::Bow },
        { Action::Arrow, kShot, "gem.GasArrow", "가스 화살 · 독 구름", 2.5f },
        { Action::Bow },
        { Action::Load, kShot, "gem.LightningArrow" },
        { Action::Reserve, 1, "gem.ProjectedMirage", "투사된 신기루 · 가스 화살 연결", 1.0f, {}, "gem.GasArrow" },
        { Action::Bow },
        { Action::Load, kShot, "gem.LightningArrow" },
        { Action::Power, 2, "gem.IceTippedArrows", "얼음촉 화살 · 다음 사격 준비", 0.4f },
        { Action::Power, 3, "gem.Barrage", "연발 사격 · 반복 사격 준비", 0.4f },
        { Action::Arrow, kShot, "gem.LightningArrow", "얼음촉 화살과 연발 사격 · 번개 화살", 3.8f },
        { Action::Bow },
        { Action::Arrow, kShot, "gem.TornadoShot", "회오리 사격 · 회오리 생성", 1.8f },
        { Action::Arrow, kShot, "gem.PoisonBurstArrow", "회오리에 독 폭발 화살 발사", 2.7f, { "sup.Efficiency2" } },
        { Action::Crossbow },
        { Action::Bolt, kShot, "gem.OilGrenade", "기름 유탄 · 기름 묻히기", 2.2f },
        { Action::Bolt, kShot, "gem.IncendiaryShot", "소이 사격 · 점화", 2.6f },

        { Action::Mace },
        { Action::Reserve, 1, "gem.ScavengedPlating", "주운 판금 · 방어구 완전 파괴에 반응" },
        { Action::Power, 2, "gem.Intimidate", "위협 · 다음 근접 공격 강화", 0.5f },
        { Action::Power, 3, "gem.ArmourBreaker", "방어구 파괴자 · 영혼과 함께 공격", 2.0f, { "sup.AncestralCall2" } },
        { Action::Row },
        { Action::Power, 4, "gem.Earthshatter", "지면 분쇄 · 균열과 기둥", 2.1f },
        // 멀리 솟은 기둥까지 함성이 닿게 다가간다.
        { Action::Power, 5, "gem.AncestralCry", "선대의 함성 · 화신과 기둥 폭발", 1.8f, {}, {}, {}, false, false, 170.0f },
        { Action::Row },  // 기둥에 넘어진 적을 다시 세운다
        { Action::Power, 6, "gem.Sunder", "산산조각 · 전방 충격파", 2.3f },
        { Action::Far },
        { Action::Power, 3, "gem.LeapSlam", "도약 강타 · 착지와 여진", 2.2f, { "sup.Aftershock1" } },
        { Action::Far },  // 도약 강타에 넘어진 적을 다시 세운다
        { Action::Power, 4, "gem.ForgeHammer", "대장간 망치 · 투척", 1.7f },
        { Action::Press, 4, "gem.ForgeHammer", "대장간 망치 · 회수", 2.0f },
        { Action::Close },
        { Action::Power, 7, "gem.Pounce", "급습 · 동결의 징표 발동", 2.5f, {}, "gem.FreezingMark" },
        { Action::Shield },
        { Action::Reserve, 1, "gem.MagmaBarrier", "마그마 장벽 · 방패 막기" },
        { Action::Power, 2, "gem.ResonatingShield", "공명하는 방패 · 방어 유지", 2.8f },

        { Action::Mace },
        { Action::Reserve, 1, "gem.DefianceBanner", "저항의 깃발 준비" },
        { Action::Press, 1, "gem.DefianceBanner", "저항의 깃발 · 방어도와 회피", 2.5f },
        { Action::Reserve, 2, "gem.DreadBanner", "공포의 깃발 준비" },
        { Action::Press, 2, "gem.DreadBanner", "공포의 깃발 · 상태 이상 한계치", 2.5f },
        { Action::Reserve, 3, "gem.Convalescence", "요양 · 보호막 준비" },
        { Action::Press, 3, "gem.Convalescence", "요양 · 즉시 재충전", 2.8f },
        { Action::Mages },
        { Action::Reserve, 1, "gem.SkeletalStormMage", "해골 폭풍 마법사 · 첫 소환" },
        { Action::Reserve, 2, "gem.SkeletalStormMage", "해골 폭풍 마법사 · 둘째 소환", 2.5f },
        { Action::Press, 1, "gem.SkeletalStormMage", "남은 마법사에게 사체 벼락 명령", 2.8f },
        { Action::Power, 3, "gem.PainOffering", "고통의 공물 · 부활 뒤 한 기를 희생", 0.7f },
    };

    // scenes=impacts에서 무기로 때리는 스킬의 맞은 반응만 짧게 본다. 망치 투척은 엔진의 근접 타격을 거치지 않는다.
    inline constexpr Step kWeaponSteps[] = {
        { Action::Mace },
        { Action::Power, 3, "gem.ArmourBreaker", "방어구 파괴자", 2.0f },
        { Action::Row },
        { Action::Power, 6, "gem.Sunder", "산산조각", 2.3f },
        { Action::Power, 4, "gem.Earthshatter", "지면 분쇄", 2.3f },
        { Action::Power, 5, "gem.ForgeHammer", "대장간 망치 · 투척", 1.7f },
        { Action::SwordPair },
        { Action::Power, 6, "gem.GladiatorsProwess", "검투사의 기량", 2.3f },
        { Action::Power, 5, "gem.BloodiedBlade", "피 묻은 칼날", 2.1f },
        { Action::Dagger },
        { Action::Power, 7, "gem.ShadowAssault", "그림자 공격", 3.0f },
        { Action::Sword },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출", 3.4f, {}, {}, Given::Frenzy },
    };

    // scenes=eviscerate에서 되풀이한다.
    inline constexpr Step kEviscerateSteps[] = {
        { Action::Sword },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 격분이 없으면 보통 강공격", 2.0f },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 격분 셋을 쓰는 연타", 3.4f, {}, {}, Given::Frenzy },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 적이 모두 막아도 이어지는 연타", 3.4f, {}, {}, Given::Frenzy, false, true },
        { Action::Close },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 1인칭에서 시작한 연타", 3.4f, {}, {}, Given::Frenzy, true },
        { Action::Frail },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 마지막 적까지 쓰러뜨리는 연타", 5.0f, {}, {}, Given::Frenzy },
    };

    // 조건이 없을 때의 모습은 위의 표와 0.5의 장면에 있다. 여기서는 조건을 갖춘 모습만 이어서 보인다.
    inline constexpr Step kConditionSteps[] = {
        { Action::Sword },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 격분이 없으면 보통 강공격", 2.0f },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 격분 셋을 쓰는 연타", 3.4f, {}, {}, Given::Frenzy },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 적이 모두 막아도 이어지는 연타", 3.4f, {}, {}, Given::Frenzy, false, true },
        { Action::Faint },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 적이 죽을 때마다 더 이어지는 연타", 4.6f, {}, {}, Given::Frenzy },
        { Action::Close },
        { Action::Heavy, kBlade, "gem.Eviscerate", "내장 적출 · 1인칭에서 시작한 연타", 3.4f, {}, {}, Given::Frenzy, true },
        { Action::Close },
        { Action::Strike, kBlade, "gem.Engage", "교전 · 흘려보낸 적이 없을 때", 1.8f },
        { Action::Strike, kBlade, "gem.Engage", "교전 · 공격을 흘려보낸 적에게 반격", 2.4f, {}, {}, Given::Parried },
        { Action::Spells },
        { Action::Cast, 0, "gem.Fireball", "화염구 · 화염 주입 소모", 2.6f, {}, {}, Given::FireInfusion },
        { Action::Cast, 0, "gem.Spark", "전기불꽃 · 냉기 주입 소모", 2.8f, {}, {}, Given::ColdInfusion },
        { Action::Cast, 0, "gem.FrostDarts", "서리 화살침 · 냉기 주입 소모", 2.8f, {}, {}, Given::ColdInfusion },
        { Action::Cast, 0, "gem.BallLightning", "구형 번개 · 화염 주입 소모", 5.0f, {}, {}, Given::FireInfusion },
        { Action::Cast, 0, "gem.Arc", "연쇄 번개 · 번개 주입 소모", 2.2f, {}, {}, Given::LightningInfusion },
        { Action::Cast, 0, "gem.IceNova", "얼음 폭발 · 냉기 주입 소모", 3.2f, {}, {}, Given::ColdInfusion },
        { Action::Cast, 0, "gem.Snap", "돌발 · 불타는 적", 3.0f, {}, {}, Given::Burning },
        { Action::Cast, 0, "gem.Snap", "돌발 · 감전된 적", 3.0f, {}, {}, Given::Shocked },
        { Action::Spells },
        { Action::Cast, 0, "gem.Comet", "혜성 · 화염 주입 소모", 2.6f, {}, {}, Given::FireInfusion },
        { Action::Cast, 0, "gem.Firestorm", "화염 폭풍 · 화염 주입 소모", 3.4f, {}, {}, Given::FireInfusion },
        { Action::Cast, 0, "gem.FrostWall", "서리 방벽 · 번개 주입 소모", 3.0f, {}, {}, Given::LightningInfusion },
        { Action::Spells },
        { Action::Cast, 4, "gem.Thunderstorm", "뇌우 · 비를 내린다", 0.6f },
        { Action::Cast, 0, "gem.Entangle", "얽어매기 · 비에 젖어 더 자란 덩굴", 3.6f, {}, {}, Given::Rain },

        { Action::Bow },
        { Action::Load, kShot, "gem.IceShot" },
        { Action::Power, 3, "gem.Barrage", "연발 사격 · 격분 충전 소모", 0.4f, {}, {}, Given::Frenzy },
        { Action::Arrow, kShot, "gem.IceShot", "격분으로 늘어난 연발 사격 · 얼음 화살", 3.8f },
        { Action::Arrow, kShot, "gem.RainOfArrows", "화살비 · 격분 충전 소모", 5.0f, {}, {}, Given::Frenzy },

        { Action::SwordPair },
        { Action::Power, 5, "gem.BloodiedBlade", "피 묻은 칼날 · 격분 충전 소모", 2.4f, {}, {}, Given::Frenzy },

        { Action::Mace },
        { Action::Row },
        { Action::Power, 6, "gem.Sunder", "산산조각 · 방어구가 완전히 부서진 적", 2.6f, {}, {}, Given::BrokenArmour },
        { Action::Far },
        { Action::Power, 3, "gem.LeapSlam", "도약 강타 · 방어구가 완전히 부서진 적", 2.6f, {}, {}, Given::BrokenArmour },
    };
}
