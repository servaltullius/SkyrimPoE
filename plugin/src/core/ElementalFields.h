#pragma once

#include "core/DataPack.h"
#include "core/FieldSpells.h"
#include "core/MonsterModSystem.h"

#include <cstddef>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct ComputedSkillStats;
    struct Gen1CastData;
    struct StatSnapshot;

    inline constexpr std::string_view kFrostBombId = "gem.FrostBomb";
    inline constexpr std::string_view kElementalWeaknessId = "gem.ElementalWeakness";
    inline constexpr std::string_view kDespairId = "gem.Despair";
    [[nodiscard]] constexpr bool IsFieldCurse(std::string_view id) noexcept
    {
        return id == kElementalWeaknessId || id == kDespairId;
    }
    [[nodiscard]] constexpr bool IsElementalField(std::string_view id) noexcept
    {
        return id == kFrostBombId || IsFieldCurse(id) || IsPlacedSpell(FieldKindOf(id));
    }

    struct ElementalField
    {
        bool bomb{};
        double radius{}, delay{}, duration{}, maximumLevel{};
        double initialPct{}, incrementPct{}, capPct{}, limit{}, chillMorePct{};
        bool chaosCurse{}, aura{};
        [[nodiscard]] bool CanAffect(unsigned level) const noexcept { return maximumLevel == 0 || level <= maximumLevel; }
    };

    [[nodiscard]] std::optional<ElementalField> ReadElementalField(const DataPack& pack, std::string_view id,
        std::uint8_t level, const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);

    // 비용 확정 전과 실제 설치에서 동일한 젬·피해원·보조 조건을 확인한다.
    [[nodiscard]] std::optional<ElementalField> PrepareElementalField(const DataPack& pack, const StatSnapshot& stats,
        const ComputedSkillStats& slot, const GemInstance& gem, const Gen1CastData& delivery);

    struct FieldOccupancy { std::size_t pending{}, bombs{}; };
    enum class FieldPlacement { Reject, Append, ReplaceBomb };
    // 장면을 사용할 수 없으면 nullopt, 새 월드·지도 회차는 빈 대기열이다.
    [[nodiscard]] FieldPlacement PlanFieldPlacement(const ElementalField& field,
        std::optional<FieldOccupancy> occupancy) noexcept;

    struct FieldTimer
    {
        // 1.0.1 표에 파동 간격은 없다. 설치 때 첫 노출 뒤 초당 네 번으로 둔다.
        static constexpr double kPulseSeconds = 0.25;
        double elapsed{};
        struct Step { unsigned pulses{}; bool finish{}; double overflow{}; };
        [[nodiscard]] Step Advance(const ElementalField& field, double seconds) noexcept;
    };

    // 저주와 노출은 따로 만료된다. 같은 효과의 재적용은 덧셈이 아닌 갱신이다.
    struct ElementalDebuffs
    {
        struct Effect { double raw{}, reduction{}, remaining{}; };
        Effect exposure, curse;
        // 기본 저주 한도는 하나다. 오라가 아닌 마지막 저주만 전염으로 퍼진다.
        bool chaosCurse{}, aura{};
        double curseLevelLimit{};
        [[nodiscard]] std::optional<ElementalField> SpreadingCurse() const noexcept;
        [[nodiscard]] static constexpr double RarityFactor(MonsterRarity rarity, bool unique) noexcept
        {
            return unique ? 0.5 : rarity == MonsterRarity::Rare ? 0.7 : rarity == MonsterRarity::Magic ? 0.85 : 1.0;
        }
        void Apply(const ElementalField& field, unsigned pulses, MonsterRarity rarity, bool unique) noexcept;
        void RemoveAura() noexcept;
        void Advance(double seconds) noexcept;
        [[nodiscard]] bool Empty() const noexcept { return exposure.remaining <= 0 && curse.remaining <= 0; }
        void AddTo(MonsterHitResistance& resistance, double oilExposure = 0.0) const noexcept;
    };
}
