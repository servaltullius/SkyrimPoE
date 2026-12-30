#pragma once

#include "core/DataPack.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <unordered_map>
#include <unordered_set>

namespace SkyrimPoE::Core
{
    struct BowFieldStats
    {
        double duration{}, fuse{}, cooldown{}, slow{}, exposure{}, igniteMult{};
        double recoveryPct{};
        [[nodiscard]] double Recharge(double extraRecoveryPct = 0) const noexcept
        {
            return cooldown / std::max(0.1, 1.0 + (recoveryPct + extraRecoveryPct) / 100.0);
        }
        double gasDamage{}, explosionDamage{}, growth{}, maxGrowth{};
        double captureRadius{}, novaRange{}, copyMult{}, physicalPerSecond{};
        unsigned maxCaptures{}, copies{}, limit{};
        [[nodiscard]] double RadiusFactor(double elapsed) const noexcept
        {
            return 1.0 + std::clamp(elapsed * growth, 0.0, maxGrowth);
        }
    };

    struct PreparedBow
    {
        unsigned attacks{}, repeats{}, perFrenzy{}, fragments{};
        double duration{}, repeatMult{}, cooldownRatio{}, maxCooldown{};
        double convert{}, damage{}, radius{}, detonation{}, minRange{}, maxRange{}, triggerCooldown{};
        [[nodiscard]] double Cooldown(double minimum, double attackTime) const noexcept
        {
            return std::max(minimum, std::min(maxCooldown, cooldownRatio * attackTime));
        }
    };
    [[nodiscard]] std::optional<PreparedBow> ReadPreparedBow(const DataPack& pack, const GemInstance& item,
        const SkillLevelBonuses& bonuses, std::uint8_t quality);

    struct MirageStats { double duration{}, cooldown{}, damageMult{}; };
    [[nodiscard]] std::optional<MirageStats> ReadMirageStats(const DataPack& pack, const GemInstance& item,
        const SkillLevelBonuses& bonuses, std::uint8_t quality);

    // One token per use, shared by the original arrows, their branches and all repeats.
    struct BowUse
    {
        std::optional<PreparedBow> ice;
        unsigned repeats{};
        double repeatMult{1};
        std::unordered_set<std::uint32_t> struck;
        [[nodiscard]] bool Claim(std::uint32_t target)
        {
            return ice && target && struck.insert(target).second;
        }
    };

    struct BowPreparation
    {
        PreparedBow barrage{}, ice{};
        void Advance(double seconds) noexcept;
        [[nodiscard]] BowUse Take(bool repeatable, bool sustained) noexcept;
    };

    // One recharge clock per gem. Consecutive throws do not restart the first recharge.
    struct GrenadeCharges
    {
        static constexpr unsigned capacity = 3;
        unsigned missing{};
        double remaining{};
        [[nodiscard]] bool Available() const noexcept { return missing < capacity; }
        [[nodiscard]] bool Spend(double cooldown) noexcept;
        // OilGrenadePlayer: crossbow_barrage_uses_manual_cooldown_each_time.
        [[nodiscard]] unsigned SpendVolley(unsigned requested, double cooldown) noexcept
        {
            unsigned spent{};
            while (spent < requested && Spend(cooldown)) ++spent;
            return spent;
        }
        void Advance(double elapsed) noexcept;
    private:
        double interval_{};
    };

    // A door can briefly leave the player without a loaded cell. It doesn't start
    // a new combat generation or map run, so it can't restore spent charges.
    struct BowSession
    {
        std::uint64_t generation{}, run{};
        bool operator==(const BowSession&) const = default;
    };

    struct BowResources
    {
        BowSession session;
        BowPreparation power;
        std::uint64_t barrageID{}, iceID{};
        double cooldown{}, triggerCooldown{};
        std::unordered_map<std::uint64_t, GrenadeCharges> grenades;
        void Enter(BowSession next)
        {
            if (session != next) {
                *this = {};
                session = next;
            }
        }
    };

    struct MirageTrigger
    {
        std::uint64_t source{}, weapon{};
        bool wasSprinting{};
        double remaining{}, cooldown{}, untilNext{};
        void LeaveWorld(bool sameSession) noexcept
        {
            const double carry = sameSession ? cooldown : 0;
            *this = {};
            cooldown = carry;
        }
        // A sprint already in progress at equip/load is not a new dodge.
        // Without a target nearby the sprint is just travel and does not spend the cooldown.
        [[nodiscard]] bool Step(std::uint64_t item, std::uint64_t equipped, bool sprinting, double elapsed,
            const MirageStats& stats, bool targets = true) noexcept;
        // While the player cannot act. Time runs on, and a sprint that began or lasted through it is not a new dodge.
        void Wait(std::uint64_t item, std::uint64_t equipped, bool sprinting, double elapsed) noexcept;
    };

    // Squared distance to a finite projectile segment. Reject points behind the muzzle.
    [[nodiscard]] std::optional<double> TornadoEntry(const std::array<float, 3>& start,
        const std::array<float, 3>& end, const std::array<float, 3>& center, double radius) noexcept;
}
