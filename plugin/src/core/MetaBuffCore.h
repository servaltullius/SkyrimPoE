#pragma once

#include "core/DataPack.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace SkyrimPoE::Core
{
    class DataPack;
    struct GemInstance;

    enum class MetaEnergyTrigger
    {
        CriticalHit,
        Ignite,
        Shock,
        Freeze
    };

    struct MetaGemValues
    {
        double energyGeneratedIncreasedPercent = 0.0;
        double criticalHitCentienergyPerPower = 0.0;
        double igniteCentienergyPerPower = 0.0;
        double shockCentienergyPerPower = 0.0;
        double freezeCentienergyPerPower = 0.0;
        double millisecondsPerEnergy = 0.0;
        double triggeredDamageMorePercent = 0.0;
    };

    struct IronWardValues
    {
        double maxStoredDamagePoe = 0.0;
        double gainsPercent = 0.0;
        double areaMorePercentPerChargePercent = 0.0;
        double novaBaseRadiusPoe = 0.0;  // 노바 효과(IronWardNovaPlayer)의 기본 반경(PoE 단위)
        double novaStunBuildupMorePercent = 0.0;
    };

    struct ArcticArmourValues
    {
        double stageIntervalMs = 0.0;
        std::uint32_t maxStages = 0;
        double minColdPerStagePoe = 0.0;
        double maxColdPerStagePoe = 0.0;
        double cooldownSeconds = 0.0;
        double critChancePercent = 0.0;
        double chillMorePercent = 0.0;
        double freezeBuildupMorePercent = 0.0;
    };

    struct TimeOfNeedValues
    {
        double intervalMs = 0.0;
        double lifePerActivationPoe = 0.0;
        // cooldown_recovery_modifiers_also_apply_to_repeat_interval: 재사용 대기 회복 속도가 주기에도 붙는지
        bool cooldownRecoveryAppliesToInterval = false;
    };

    // 보유 레벨(1~20)을 확인한 뒤 스킬과 추가 효과에 같은 보너스 행을 쓴다. 해당 젬, 행, 필수 스탯이 없으면 빈 값을 반환한다.
    // 메타 젬은 런타임이 구현한 발동 방식(최대 에너지에서 발동, 최대 에너지 = 담긴 스킬의 합, 담긴 스킬은
    // 메타가 발동, 메타 자신은 피해 없음)의 플래그가 모두 있어야 읽는다. 철의 수호는 노바가 범위 피해를 주는 범위 적중이어야 읽는다.
    [[nodiscard]] std::optional<MetaGemValues> ReadMetaGemValues(
        const DataPack& pack, const std::string& gemId, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);
    [[nodiscard]] std::optional<IronWardValues> ReadIronWardValues(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);
    [[nodiscard]] std::optional<ArcticArmourValues> ReadArcticArmourValues(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);
    [[nodiscard]] std::optional<TimeOfNeedValues> ReadTimeOfNeedValues(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);

    [[nodiscard]] unsigned MetaMonsterPower(bool isBossOrDragon) noexcept;
    // damagePoe는 완화 전 치명타 피해 또는 점화 총 피해다. 감전과 동결은 피해와 임계값을 쓰지 않는다.
    // critNormalMult는 치명타 시 시전이 보스와 드래곤이 아닌 적에게서 얻는 에너지에만 곱한다(결정 572). 1이면 원작 식이다.
    [[nodiscard]] double ComputeMetaEnergyGain(
        const MetaGemValues& values, MetaEnergyTrigger trigger, bool isBossOrDragon,
        double damagePoe, double ailmentThresholdPoe, double critNormalMult) noexcept;
    // 실행할 수 있는 원본 주문의 시전 시간만 받는다. 유한한 비양수 값은 기본 시전 시간을 쓴다.
    [[nodiscard]] double ComputeNativeMetaMaxEnergy(
        const MetaGemValues& values, std::span<const double> chargeTimesSeconds) noexcept;
    // 켜기 상태는 호출자가 추적한다. 소켓 순서대로 자식의 키, 레벨, 소켓 수를 비교한다.
    [[nodiscard]] std::string MakeMetaEnergySignature(const GemInstance& meta);

    struct MetaMagickaResult
    {
        std::vector<bool> castBySocket;
        double remainingMagicka = 0.0;
    };

    [[nodiscard]] MetaMagickaResult ResolveMetaMagickaCosts(
        double magicka, std::span<const double> costsInSocketOrder);

    class MetaEnergyState
    {
    public:
        // 최대에 닿으면 한 번의 발동 신호를 내고 넘침을 버린다.
        [[nodiscard]] bool AddEnergy(double gained, double maxEnergy) noexcept;
        void RefundHalfSpent(double spent) noexcept;
        [[nodiscard]] double Energy() const noexcept { return energy_; }
        [[nodiscard]] double DisplayEnergy() const noexcept;
        void Reset() noexcept { energy_ = 0.0; }

    private:
        double energy_ = 0.0;
    };

    struct IronWardNova
    {
        double damagePoe = 0.0;
        double chargePercent = 0.0;
        double areaMultiplier = 1.0;
    };

    class IronWardState
    {
    public:
        // 방어도 또는 피해 경감으로 막은 물리 피해를 PoE 단위로 받는다.
        void Store(const IronWardValues& values, double mitigatedPhysicalDamagePoe) noexcept;
        [[nodiscard]] double StoredDamagePoe() const noexcept { return storedDamagePoe_; }
        [[nodiscard]] std::optional<IronWardNova> Release(const IronWardValues& values) noexcept;

    private:
        double storedDamagePoe_ = 0.0;
    };

    struct ArcticArmourHit
    {
        bool isMelee = false;
        bool isBowOrCrossbow = false;
        bool blocked = false;
        bool evaded = false;
    };

    struct ArcticArmourBurst
    {
        double minColdDamagePoe = 0.0;
        double maxColdDamagePoe = 0.0;
        double critChancePercent = 0.0;
        double chillMorePercent = 0.0;
        double freezeBuildupMorePercent = 0.0;
        std::uint32_t stages = 0;  // 소모 전 단계 수(피해원 계산을 쓰는 런타임이 단계당 피해에 곱한다)
    };

    class ArcticArmourState
    {
    public:
        void Advance(const ArcticArmourValues& values, double dtSeconds) noexcept;
        [[nodiscard]] std::uint32_t Stages() const noexcept { return stages_; }
        [[nodiscard]] std::optional<ArcticArmourBurst> OnHit(
            const ArcticArmourValues& values, const ArcticArmourHit& hit) noexcept;

    private:
        std::uint32_t stages_ = 0;
        double stageElapsedSeconds_ = 0.0;
        double cooldownRemainingSeconds_ = 0.0;
    };

    struct TimeOfNeedPulse
    {
        std::uint64_t activations = 0;
        double lifePerActivationPoe = 0.0;
    };

    // 재사용 대기 회복 속도는 values.cooldownRecoveryAppliesToInterval일 때만 주기를 줄인다.
    [[nodiscard]] double ComputeTimeOfNeedIntervalSeconds(
        const TimeOfNeedValues& values, double cooldownRecoveryIncreasedPercent) noexcept;

    class TimeOfNeedState
    {
    public:
        // 큰 dt에서는 건너간 주기 수를 묶어서 반환한다.
        [[nodiscard]] TimeOfNeedPulse Advance(
            const TimeOfNeedValues& values, double cooldownRecoveryIncreasedPercent, double dtSeconds) noexcept;

    private:
        double elapsedSeconds_ = 0.0;
    };
}
