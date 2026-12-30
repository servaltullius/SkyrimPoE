#pragma once

#include "core/DataPack.h"
#include "core/Types.h"

#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    inline constexpr std::string_view kInfernalCryId = "gem.InfernalCry";
    inline constexpr std::string_view kWhispersId = "gem.WhispersOfTheDamned";
    [[nodiscard]] constexpr bool IsWarcry(std::string_view id) noexcept
    {
        return id == kInfernalCryId || id == kWhispersId;
    }

    struct WarcryEmpowerment
    {
        double firePct{}, chaosPct{};
        std::uint64_t rallyAction{};
        // 한 공격을 확정할 때 1회 얻고, 그 공격의 각 피해 묶음에 적용한다. 두 추가 피해는 서로를 늘리지 않는다.
        void Apply(DamagePacket& damage, bool dealNoElemental = false, bool dealNoChaos = false) const noexcept;
    };

    struct TargetAilmentHitDamage;
    // The same converted base feeds every gain. Keep only its fire and chaos coefficients
    // so a charge consumed after the skill snapshot can use the original hit calculation.
    struct WarcryGainBasis
    {
        DamageRange converted;
        double fireMore{}, chaosMore{}, fireIncrease{}, chaosIncrease{};

        void Apply(WarcryEmpowerment bonus, DamagePacket& hit, TargetAilmentHitDamage& target,
            bool noElemental = false, bool noChaos = false) const noexcept;
    };

    struct WarcrySkill
    {
        bool infernal{};
        double radius{}, duration{}, gainPct{}, powerPerUse{}, powerCap{};
        double sharePct{}, perTargetPct{}, minShareModifierPct{};
        double explosionDelay{}, explosionRadius{}, explosionMultiplier{}, fireMorePerPower{};

        [[nodiscard]] unsigned EmpowerCount(unsigned power) const noexcept;
        [[nodiscard]] double SharedFraction(std::size_t linked) const noexcept;
        [[nodiscard]] bool CanBypass(unsigned endurance) const noexcept { return infernal && endurance > 0; }
    };

    [[nodiscard]] std::optional<WarcrySkill> ReadWarcry(const DataPack& pack, std::string_view id,
        std::uint8_t level, const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);

    struct WarcryCharges
    {
        unsigned remaining{};
        double gainPct{};
        void Replace(const WarcrySkill& skill, unsigned power) noexcept;
        [[nodiscard]] double Take(bool eligible) noexcept;
    };

    // 한 연결의 누적 손실과 각 대상이 직접 일으킨 몫을 따로 기록한다. 적중마다 대상을 순회하지 않는다.
    struct LinkedLoss
    {
        double total{};
        struct Member
        {
            double exempt{};
            [[nodiscard]] double Due(const LinkedLoss& group) const noexcept;
        };
        void Add(Member& source, double chaosLoss, double fraction) noexcept;
    };

    void ConvertCombust(DamagePacket& damage, double fireMorePerPower, unsigned power) noexcept;
}
