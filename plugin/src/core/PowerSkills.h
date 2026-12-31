#pragma once

#include "core/DataPack.h"

#include "core/SkillBuffs.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    class DataPack;
    enum class MonsterRarity : std::uint8_t;
    struct SkillEffectDefinition;

    // 포효 키(대리 파워)로 쓰는 스킬. 종류마다 쓸 수 있는 조건과 실행이 다르다.
    enum class PowerKind : std::uint8_t
    {
        None,
        Guard,     // 세대 0 용암 방패
        IronWard,  // 저장한 피해를 방출
        Banner,    // 영광을 써서 오라를 설치
        Mark,      // 겨눈 적에게 징표
        Offering,  // 겨눈 소환수를 꿰어 버프
        FreezingMark,
        Sandblast,
        InfernalCry,
        WhispersOfTheDamned,
        SwordAction,
        Dagger,
        Crush,
        Barrage,
        IceTippedArrows,
        Rally,
        Recovery,
        Retinue,
    };

    inline constexpr std::string_view kWarBannerGemId = "gem.WarBanner";
    inline constexpr std::string_view kSnipersMarkGemId = "gem.SnipersMark";
    inline constexpr std::string_view kSoulOfferingGemId = "gem.SoulOffering";

    [[nodiscard]] PowerKind PowerKindOf(const SkillEffectDefinition& def, std::uint32_t gemGeneration) noexcept;
    [[nodiscard]] PowerKind PowerKindOf(std::string_view gemId) noexcept;  // 세대 1 젬만

    // Hand casts and powers share proxy slots. A cast cannot transfer to a newly socketed gem.
    struct ApprovedGemCast
    {
        std::uint64_t instance{};
        PowerKind power{};

        [[nodiscard]] bool Matches(std::uint64_t saved, std::string_view savedId,
            std::uint64_t computed, std::string_view computedId) const noexcept
        {
            return instance && instance == saved && instance == computed && !savedId.empty() &&
                savedId == computedId && PowerKindOf(computedId) == power;
        }
    };

    [[nodiscard]] constexpr bool IsMarkPower(PowerKind kind) noexcept
    {
        return kind == PowerKind::Mark || kind == PowerKind::FreezingMark;
    }

    [[nodiscard]] constexpr bool IsWarcryPower(PowerKind kind) noexcept
    {
        return kind == PowerKind::InfernalCry || kind == PowerKind::WhispersOfTheDamned;
    }

    // 철의 수호와 깃발은 각각 저장한 피해와 영광을 쓴다. 모래돌풍에는 영광과 마나가 모두 필요하다.
    [[nodiscard]] constexpr bool PowerCostsMana(PowerKind kind) noexcept
    {
        return kind == PowerKind::Guard || IsMarkPower(kind) || kind == PowerKind::Offering ||
            kind == PowerKind::Sandblast || IsWarcryPower(kind) || kind == PowerKind::SwordAction ||
            kind == PowerKind::Dagger || kind == PowerKind::Crush || kind == PowerKind::Barrage ||
            kind == PowerKind::IceTippedArrows || kind == PowerKind::Rally || kind == PowerKind::Recovery ||
            kind == PowerKind::Retinue;
    }

    inline constexpr std::array<std::string_view, 3> kBannerIds{
        kWarBannerGemId, "gem.DefianceBanner", "gem.DreadBanner"
    };
    [[nodiscard]] constexpr std::optional<std::size_t> BannerIndex(std::string_view id) noexcept
    {
        for (std::size_t i = 0; i < kBannerIds.size(); ++i) if (id == kBannerIds[i]) return i;
        return {};
    }

    struct BannerClock
    {
        double remaining{}, elapsed{}, linger{};
        bool inside{};
        enum class Result { Active, Expired, Cancelled };
        [[nodiscard]] Result Advance(double dt, bool present, bool covered, double lingerSeconds) noexcept;
    };

    struct BannerSkill
    {
        double gloryCost = 0.0;
        double gloryPerPower = 0.0;       // 공격 적중마다 적의 Power 1당 얻는 영광
        double uniqueGloryMult = 1.0;     // 고유 적에게서 얻는 영광의 배율
        double radiusPoe = 0.0;
        double durationSec = 0.0;
        BannerBuff buff;
    };

    struct MarkSkill
    {
        double durationSec = 0.0;
        double critBonusPct = 0.0;
    };

    struct OfferingSkill
    {
        double durationSec = 0.0;
        double spellDamageIncPct = 0.0;
    };

    // 보유 레벨(1~20)과 품질의 값. 젬이나 필수 스탯이 없으면 비어 있다. 지속 시간·범위 증가는 넣지 않은 값이다.
    [[nodiscard]] std::optional<BannerSkill> ReadBannerSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);
    [[nodiscard]] std::optional<BannerSkill> ReadBannerSkill(const DataPack& pack, std::string_view id, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);
    [[nodiscard]] std::optional<MarkSkill> ReadMarkSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);
    [[nodiscard]] std::optional<OfferingSkill> ReadOfferingSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);

    // 고유 적은 우두머리와 용이다.
    // 저격수의 징표를 발동시키면 얻는 격분 충전: 일반·마법 1, 희귀 2, 고유 3.
    [[nodiscard]] unsigned MarkFrenzyCharges(MonsterRarity rarity, bool isBossOrDragon) noexcept;
    // KeywordPopups.Power: 일반 1, 마법 2, 희귀 5, 고유 20.
    [[nodiscard]] unsigned MonsterPower(MonsterRarity rarity, bool isBossOrDragon) noexcept;
}
