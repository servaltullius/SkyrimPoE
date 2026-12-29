#pragma once

#include "core/DataPack.h"

#include "core/Types.h"
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace SkyrimPoE::Core
{
    class DataPack;
    struct StatSnapshot;
    struct SupportDamage;
    struct ComputedSkillStats;

    // 전령 폭발의 원소 피해가 받는 증가의 합(%). 연결한 공격의 전령은 범위 공격 피해로서 공격·원소 증가도 받는다.
    [[nodiscard]] double HeraldIncreasePct(DamageType element, const StatSnapshot& stats,
        const SupportDamage& support, bool connected) noexcept;
    // 전령 폭발의 치명타 확률(%). 기본 확률을 주는 패시브가 없으면 0이다. slot이 없으면 칸의 보조를 셈하지 않는다.
    [[nodiscard]] double HeraldCritChancePct(const StatSnapshot& stats, const ComputedSkillStats* slot) noexcept;

    // The elemental and gained physical portions share one critical roll.
    [[nodiscard]] DamagePacket HeraldAttackDamage(DamageType element, double base, double elementalFactor,
        double critFactor, const StatSnapshot& stats, const SupportDamage& support, bool connected, bool opening) noexcept;

    // 공격 폭발(얼음·천둥·1.0의 재)의 반경은 칸이 계산한다(ComputedSkillStats::areaOfEffectMod). 여기는 칸의 계산을 쓰지 않는 나머지다.
    enum class HeraldEffect { Ash, Plague };
    [[nodiscard]] double HeraldRadius(const StatSnapshot* stats, double radius, HeraldEffect effect) noexcept;

    // 켜 둔 전령의 구성을 가리키는 값. 젬이나 꽂은 보조가 바뀌면 달라지고 0이 되지 않는다.
    [[nodiscard]] std::uint64_t HeraldSource(const GemInstance& gem) noexcept;

    enum class KillSource { WeaponHit, Spell, HeraldEffect, DamageOverTime, Other, SecondaryAttack };

    struct KillEvent
    {
        KillSource source = KillSource::Other;
        bool victimFrozen = false;
        bool victimShocked = false;
        double killingBlowDamage = 0.0;
        double lifeBeforeBlow = 0.0;
        double victimMaxLife = 0.0;
        bool victimPoisoned = false;
        bool playerFinalBlow = false;  // Also covers a player kill with no tracked damage source.
    };

    struct ActiveHeralds
    {
        std::optional<int> iceLevel;
        std::optional<int> ashLevel;
        std::optional<int> thunderLevel;
        bool iceDeadly = false;
        bool ashDeadly = false;
        bool thunderDeadly = false;
        std::optional<int> plagueLevel;
        SkillLevelBonuses requiredAttributeSkillLevels{};
        std::optional<std::size_t> ashSlot, iceSlot, thunderSlot;
        std::uint8_t iceQuality{}, ashQuality{}, thunderQuality{}, plagueQuality{};
    };

    struct HeraldHit
    {
        double attackDamageMultiplier = 0.0;
        double radius = 0.0;
        double physicalConversionPct = 0.0;
        double damageMultiplier = 1.0; // 치명적인 전령 보조
    };

    struct HeraldIgnite
    {
        double overkillDamage = 0.0;
        double baseIgniteDamagePerSec = 0.0;
        double durationSec = 0.0;
        double radius = 0.0;
        double damageMultiplier = 1.0; // 기본 초당 피해에 곱할 치명적인 전령 배율
    };

    struct ThunderSetup
    {
        int maxHits = 0;
        HeraldHit hit;
    };

    struct HeraldPoisonSpread
    {
        double radius = 0.0;
        double hinderChancePct = 0.0;
        unsigned enemiesPerPoison = 0;  // AilmentSystem::SpreadPoisonsAt
    };

    struct HeraldKillResult
    {
        std::optional<HeraldHit> ice;
        std::optional<HeraldIgnite> ash;
        struct AshAttack
        {
            double fireDamage;  // Same units as the killing blow, including difficulty.
            double radius;
        };
        std::optional<AshAttack> ashAttack;
        std::optional<ThunderSetup> thunder;
        std::optional<HeraldPoisonSpread> plague;
    };

    [[nodiscard]] HeraldKillResult EvaluateHeraldKill(const KillEvent& event, const ActiveHeralds& active, const DataPack& pack);

    // 천둥의 전령 대기(PoB: 감전된 적을 처치한 "뒤"의 공격 적중에 번개).
    // 호출 순서 계약: 한 적중을 처리할 때 OnWeaponHit을 먼저 부르고, 그 적중이 처치였으면 그다음에 OnKill을 부른다.
    // 순서를 뒤집으면 처치한 적중이 새로 채운 대기를 바로 하나 써 버린다.
    class ThunderState
    {
    public:
        void OnKill(const HeraldKillResult& result, std::uint64_t source) noexcept;
        // 지금 켜져 있는 전령(없으면 0)이 채운 대기가 아니면 버린다.
        void KeepOnly(std::uint64_t source) noexcept;
        [[nodiscard]] std::optional<HeraldHit> OnWeaponHit(KillSource source) noexcept;
        void Reset() noexcept;
        [[nodiscard]] int RemainingHits() const noexcept { return pending_.maxHits; }

    private:
        ThunderSetup pending_;
        std::uint64_t source_ = 0;
    };
}
