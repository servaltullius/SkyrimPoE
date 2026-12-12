#pragma once

#include "core/AilmentSystem.h"
#include "core/NativeBinding.h"
#include "core/SkillSystem.h"

#include <unordered_set>

namespace SkyrimPoE::Core
{
    enum class BowGemEffect { LightningBeams, IceShards, PoisonBurst, StormcallerBolt };

    [[nodiscard]] constexpr bool BowGemUsesTerrainImpact(BowGemEffect effect) noexcept
    {
        return effect == BowGemEffect::LightningBeams || effect == BowGemEffect::StormcallerBolt;
    }

    struct StormcallerBoltStats
    {
        double delaySec = 0.0;
        double attackDamageMult = 0.0;
        double shockRadiusSkyrim = 0.0;
        SkillAilmentModifiers ailments;
    };

    struct BowGemStats
    {
        BowGemEffect effect;
        double attackDamageMult = 1.0;
        double attackSpeedMult = 1.0;
        [[nodiscard]] double DamageAtEngineSpeed() const noexcept { return attackDamageMult * attackSpeedMult; }
        double manaCost = 0.0;
        double primaryElementFraction = 0.0;
        double effectElementFraction = 0.0;
        SkillAilmentModifiers primaryAilments{};
        double radiusSkyrim = 0.0;
        unsigned count = 0;
        unsigned beamChains = 0;
        bool arrowCannotChain = false;
        double shardSpreadRadians = 0.0;
        double shardSpeedVariation = 0.0;
        double poisonDurationSec = 0.0;
        std::optional<StormcallerBoltStats> stormcallerBolt;
    };

    [[nodiscard]] std::optional<BowGemStats> ResolveBowGemStats(
        const DataPack& pack, const std::string& gemId, std::uint8_t level,
        const std::array<int, 3>& bonuses = {});
    [[nodiscard]] SkillResourceCost BowSkillResourceCost(const BowGemStats& gem, const NativeAttackAugmentStats& supports,
        const StatSnapshot& stats, double baseMaxMagicka, double maxHealth) noexcept;
    // 이미 엔진이 계산한 화살 피해의 상태 이상용 분포. 숫자의 단위(Skyrim 또는 PoE)는 그대로 유지한다.
    [[nodiscard]] DamagePacket BowPrimaryAilmentPacket(const BowGemStats& stats, double damage,
        const NativeAttackAugmentStats& supports) noexcept;
    // 번개 줄기와 파편의 실제 피해 분포. 포악함이 막은 원소 몫은 피해에 포함하지 않는다.
    [[nodiscard]] DamagePacket BowSecondaryHitPacket(const BowGemStats& stats, double damage,
        const NativeAttackAugmentStats& supports) noexcept;
    [[nodiscard]] inline SkillAilmentModifiers BowPrimaryAilmentModifiers(const std::optional<BowGemStats>& gem,
        const NativeAttackAugmentStats& supports) noexcept
    {
        auto modifiers = gem ? gem->primaryAilments : SkillAilmentModifiers{};
        modifiers.poisonChancePct = supports.poisonChancePct;
        modifiers.heavyStunCharges = supports.heavyStunCharges;
        // 중독 보조를 함께 쓴 독 폭발 화살은 확정 중독을 폭발에서 한 번 적용한다.
        modifiers.cannotPoison = supports.dealNoChaos ||
            (supports.poisonChancePct > 0.0 && gem && gem->effect == BowGemEffect::PoisonBurst);
        return modifiers;
    }
    [[nodiscard]] double IceShardYaw(const BowGemStats& stats, unsigned index, unsigned count) noexcept;

    // 같은 화살이 만든 파편끼리 공유한다. 직격 대상과 먼저 맞은 적은 다른 파편의 피해를 받지 않는다.
    struct BowShardGroup
    {
        explicit BowShardGroup(std::uint32_t directTarget) : targets{directTarget} {}
        [[nodiscard]] bool Claim(std::uint32_t target) { return target && targets.insert(target).second; }
    private:
        std::unordered_set<std::uint32_t> targets;
    };

    struct BowShardLimits
    {
        double range{};
        double lifetime{};
        [[nodiscard]] bool Exceeded(double distance, double elapsed) const noexcept
        {
            return distance > range || elapsed > lifetime;
        }
    };
}
