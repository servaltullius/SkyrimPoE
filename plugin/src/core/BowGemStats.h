#pragma once

#include "core/DataPack.h"
#include "core/ColdBow.h"
#include "core/BowExpansion.h"

#include "core/AilmentSystem.h"
#include "core/NativeBinding.h"
#include "core/ProjectileStats.h"
#include "core/SkillSystem.h"

#include <array>
#include <unordered_set>

namespace SkyrimPoE::Core
{
    enum class BowGemEffect { LightningBeams, IceShards, PoisonBurst, StormcallerBolt, ArrowRain, Hailstorm, Fragments, FreezeShatter, Snipe,
        GasArrow, TornadoShot, OilGrenade, IncendiaryShot };

    [[nodiscard]] constexpr bool BowGemUsesTerrainImpact(BowGemEffect effect) noexcept
    {
        return effect == BowGemEffect::Hailstorm || effect == BowGemEffect::ArrowRain || effect == BowGemEffect::LightningBeams ||
            effect == BowGemEffect::StormcallerBolt || effect == BowGemEffect::Snipe ||
            effect == BowGemEffect::GasArrow || effect == BowGemEffect::TornadoShot ||
            effect == BowGemEffect::OilGrenade || effect == BowGemEffect::IncendiaryShot;
    }

    struct StormcallerBoltStats
    {
        double delaySec = 0.0;
        double attackDamageMult = 0.0;
        double shockRadiusSkyrim = 0.0;
    };

    struct FragmentStats
    {
        unsigned pierce = 0;
        double speedVariation = 0.0;       // 파편마다 다른 속도의 폭
        double yawDeviation = 8.0;
        double shatterDamageMult = 0.0;    // 동결을 소모한 얼음 폭발의 공격 피해 배율
        double shatterRadiusSkyrim = 0.0;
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
        SkillAilmentModifiers primaryAilments{};  // 화살의 직격
        SkillAilmentModifiers effectAilments{};   // 화살이 일으킨 효과(줄기·파편·폭발·낙뢰·우박)
        double arrowSpeedIncPct = 0.0;            // 화살비가 떨어지는 속도
        double radiusSkyrim = 0.0;
        unsigned count = 0;
        unsigned beamChains = 0;
        bool arrowCannotChain = false;
        double shardSpreadRadians = 0.0;
        double shardSpeedVariation = 0.0;
        double poisonDurationSec = 0.0;
        std::optional<StormcallerBoltStats> stormcallerBolt;
        std::optional<FragmentStats> fragments;
        std::optional<SnipeStats> snipe;
        std::optional<BowFieldStats> field;
        double coneAngle{}, pelletDurationMore{}, pelletDurationInc{}, extraColdConversion{};
        bool coneImpact{};
        void SetPellets(unsigned hits, bool cone) noexcept
        {
            effectAilments.igniteDurationIncPct = pelletDurationInc * hits;
            effectAilments.igniteDurationMult = 1.0 + pelletDurationMore * hits / 100.0;
            coneImpact = cone;
        }
        bool repeatable{}, sustained{};
        std::uint32_t manaPerMinute = 0;
        [[nodiscard]] double MinimumDraw() const noexcept { return snipe ? snipe->minimumSec : 1.0; }
        [[nodiscard]] bool IsHail() const noexcept { return effect == BowGemEffect::Hailstorm; }
        [[nodiscard]] bool IsRain() const noexcept { return effect == BowGemEffect::ArrowRain || IsHail(); }
        [[nodiscard]] bool UsesCrossbow() const noexcept { return IsHail() || fragments || effect == BowGemEffect::OilGrenade; }
    };

    // The child attack and sibling supports are resolved identically at launch and for the per-shot quote.
    [[nodiscard]] std::optional<SkillSlot> MirageAttackSlot(const GemInstance& parent, std::uint8_t index,
        const DataPack& pack, const StatSnapshot& stats, bool enforceRequirements);
    [[nodiscard]] NativeAttackAugmentStats MirageAttackSupports(const SkillSlot& attack, const DataPack& pack,
        const StatSnapshot& stats, bool enforceRequirements, double* intervalSpeed = nullptr);

    // A clone stays at its own firing position. A manual attack uses the player's
    // current position, including for enemies reached by a secondary effect.
    [[nodiscard]] double CloseCombatDistanceMetres(const SupportDamage& support,
        const std::array<float, 3>& player, const std::array<float, 3>& target) noexcept;

    [[nodiscard]] std::optional<BowGemStats> ResolveBowGemStats(
        const DataPack& pack, const std::string& gemId, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);
    // 이미 일반 공격 속도 증가를 받은 활에 집중 유지 속도 증가분만 더한다.
    [[nodiscard]] double SnipeChannelSpeedRatio(const NativeAttackAugmentStats& supports, const StatSnapshot& stats) noexcept;
    [[nodiscard]] SkillResourceCost BowSkillResourceCost(const BowGemStats& gem, const NativeAttackAugmentStats& supports,
        const StatSnapshot& stats, double baseMaxMagicka, double maxHealth,
        double channelSeconds = 1.0) noexcept;
    // 이미 엔진이 계산한 화살 피해의 상태 이상용 분포. 숫자의 단위(Skyrim 또는 PoE)는 그대로 유지한다.
    // weapon: 쏜 무기의 유형별 몫. 무기 옵션의 원소는 그대로 두고 물리 몫만 젬의 원소로 바꾼다.
    [[nodiscard]] DamagePacket BowPrimaryAilmentPacket(const BowGemStats& stats, double damage,
        const NativeAttackAugmentStats& supports, const WeaponHitScale& weapon = {}) noexcept;
    // 젬의 전환은 크기와 상태 이상에만 쓴다(결정 402). hit에서 전환으로 생긴 몫만 물리로 되돌린다.
    // base: 증가를 적용하기 전의 BowPrimaryAilmentPacket, weapon: 그 피해를 쏜 무기의 유형으로 나눈 것.
    [[nodiscard]] DamagePacket BowPrimaryHitPacket(DamagePacket hit, const DamagePacket& base, const DamagePacket& weapon) noexcept;
    // 번개 줄기와 파편의 실제 피해 분포. 포악함이 막은 원소 몫은 피해에 포함하지 않는다.
    [[nodiscard]] DamagePacket BowSecondaryHitPacket(const BowGemStats& stats, double damage,
        const NativeAttackAugmentStats& supports, const WeaponHitScale& weapon = {}) noexcept;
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

    struct RangedProjectileModifiers
    {
        double bowRainIncreasedPct = 0.0;
        std::uint8_t rainAdditionalCount = 0;
        double mergingDoubleChancePct = 0.0;
    };

    // Use the projectile-emitting effect's client skill types, not the ammo-loading skill's types.
    // Resolve once per release before any of its projectiles are emitted.
    template <class Roll>
    [[nodiscard]] std::uint16_t RollRangedProjectileCount(const std::unordered_set<std::string>& skillTypes,
        std::uint8_t initialCount, bool countLocked, const RangedProjectileModifiers& modifiers, Roll&& roll)
    {
        if (countLocked || initialCount == 0) {
            return initialCount;
        }

        int count = initialCount;
        if (skillTypes.contains("Rain")) {
            const auto increased = modifiers.bowRainIncreasedPct;
            const double bowMultiplier = skillTypes.contains("Bow") && std::isfinite(increased) && increased > 0.0
                ? 1.0 + increased / 100.0 : 1.0;
            if (modifiers.rainAdditionalCount > 0 || bowMultiplier > 1.0) {
                const double scaled = (count + modifiers.rainAdditionalCount) * bowMultiplier;
                count = static_cast<int>(std::min<double>(scaled, kMaxCastProjectiles));
            }
        }

        const auto mergingChance = modifiers.mergingDoubleChancePct;
        // Merging counts fragments, not separate spell casts. The three 10-fragment
        // crossbow effects must produce 20 on success, before combining target hits.
        if (skillTypes.contains("Merging") && std::isfinite(mergingChance) &&
            RollProjectileChance(mergingChance, roll)) {
            count *= 2;
        }
        return static_cast<std::uint16_t>(count);
    }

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
