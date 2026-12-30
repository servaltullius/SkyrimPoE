#pragma once

#include "core/WeaponClass.h"

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Core
{
    class DataPack;
    struct SkillEffectDefinition;
    struct SkillSlot;
    struct StatSnapshot;
    struct SupportDamage;
    struct WeaponPassives;

    namespace CrushSkills
    {
        enum class Kind : std::uint8_t { None, Sunder, Earthshatter, LeapSlam, ArmourBreaker, ForgeHammer, ResonatingShield, MagmaBarrier };

        [[nodiscard]] constexpr Kind Identify(std::string_view id) noexcept
        {
            if (id == "gem.Sunder") return Kind::Sunder;
            if (id == "gem.Earthshatter") return Kind::Earthshatter;
            if (id == "gem.LeapSlam") return Kind::LeapSlam;
            if (id == "gem.ArmourBreaker") return Kind::ArmourBreaker;
            if (id == "gem.ForgeHammer") return Kind::ForgeHammer;
            if (id == "gem.ResonatingShield") return Kind::ResonatingShield;
            if (id == "gem.MagmaBarrier") return Kind::MagmaBarrier;
            return Kind::None;
        }

        [[nodiscard]] constexpr bool IsSlam(Kind k) noexcept
        {
            return k == Kind::Sunder || k == Kind::Earthshatter || k == Kind::LeapSlam || k == Kind::ForgeHammer;
        }

        [[nodiscard]] constexpr bool IsShield(Kind k) noexcept
        {
            return k == Kind::ResonatingShield || k == Kind::MagmaBarrier;
        }

        [[nodiscard]] constexpr bool CreatesFissure(Kind k) noexcept
        {
            return k == Kind::Sunder || k == Kind::Earthshatter || k == Kind::ForgeHammer;
        }

        struct SlamSupports
        {
            double aftershockChancePct{}, ancestralBoostIntervalSec{};
            [[nodiscard]] static SlamSupports Read(const SkillSlot& slot, const DataPack& pack, const StatSnapshot* requirements);
        };

        // KeywordPopups 172 and 1151. Resolve once per action. Only a Strike gets
        // two spirits. A Slam, including its delayed damage, gets the other bonus.
        struct Ancestral
        {
            static constexpr double kEchoDamage = 0.5;
            bool boosted{}, avatarFire{};
            unsigned echoes{};
            double damage{ 1.0 };

            [[nodiscard]] static Ancestral ForUse(Kind kind, bool granted, bool avatar, bool recall = false) noexcept;
            // Forge Hammer and shield hits rebuild the packet instead of using
            // the computed skill packet. Apply to a fresh copy of the supports.
            void ApplySpecial(DamagePacket& raw, SupportDamage& support, const WeaponPassives& nodes) const noexcept;
        };

        [[nodiscard]] constexpr bool Mace(WeaponClassification w) noexcept
        {
            return w.isWarhammer ? w.kind == SkyrimWeaponKind::TwoHandAxe : w.kind == SkyrimWeaponKind::OneHandMace;
        }

        // A second melee weapon must not donate damage to a mace pair unless both qualify.
        [[nodiscard]] bool Compatible(Kind kind, WeaponClassification main, WeaponClassification off,
            bool shield, double localArmour) noexcept;

        struct Shield
        {
            DamageRange base{}, armour{}, evasion{};
            double crit{}, cycle{}, angle{}, blockInc{};
            [[nodiscard]] DamageRange Damage(double localArmour, double localEvasion) const noexcept;
            [[nodiscard]] bool InCone(double forward, double sideways) const noexcept;
            [[nodiscard]] double Interval(double speed) const noexcept;
        };

        struct ContactArea
        {
            double reach{}, splashRadius{}, splashMult{};
        };

        // Distances are in PoE units. Each spawned effect has its own source multiplier.
        struct Skill
        {
            Kind kind{};
            double attack{}, radius{}, secondary{}, secondaryRadius{}, addedTime{}, duration{};
            double dualDamage{ 1.0 }, armourBreak{}, stunMore{}, payOffStun{}, payOffDamage{}, minimumTime{}, distanceTime{};
            unsigned count{}, limit{};
            double growth{}, perSpike{}, recall{}, hammerSpeed{}, fissureDuration{}, fire{}, fissureFire{}, aftershock{};
            double breakIncrease{}, recoveryIncrease{}, accuracyPenalty{ 1.0 }, reach{}, recallSpeed{ 1.0 };
            Shield shield{};

            [[nodiscard]] static std::optional<Skill> Read(const SkillEffectDefinition& def, std::uint8_t level);
            [[nodiscard]] double Time(double weaponRate, double speed, double distanceFraction = 0.0) const noexcept;
            [[nodiscard]] double WaveLength(unsigned step, double areaMod = 1.0) const noexcept;
            [[nodiscard]] double WaveReach(double areaMod) const noexcept;
            [[nodiscard]] double SpikeMultiplier(unsigned pillars) const noexcept;
            [[nodiscard]] double StunBonus(bool broken) const noexcept;
            [[nodiscard]] ContactArea Contact(double areaMod, const WeaponPassives& nodes, bool twoHand) const noexcept;
        };

        // Convert before scaling fire/physical and before damage restrictions.
        void ConvertFire(DamagePacket& raw, double fraction) noexcept;

        // A trajectory may cover the same body with several adjacent areas. Do not hit
        // it repeatedly. Secondary bursts cannot hit their own emitter or chain.
        struct Wave
        {
            std::unordered_set<std::uint32_t> targets, bursts;
            unsigned emitted{};
            void Step() noexcept { emitted = 0; }
            [[nodiscard]] bool Touch(std::uint32_t id);
            [[nodiscard]] bool Emit(unsigned limit) noexcept;
            [[nodiscard]] bool Shock(std::uint32_t source, std::uint32_t id);
        };

        struct Imbuement
        {
            std::uint64_t gem{};
            std::uint32_t shield{};
            double fraction{};
            // Progress is retained when only the recovery rate changes. Store one charge.
            void Advance(std::uint64_t instance, std::uint32_t item, double dt, double interval) noexcept;
            [[nodiscard]] bool Consume(std::uint64_t instance, std::uint32_t item, bool raised) noexcept;
        };

        enum class HammerEnd { None, Recall, Shatter, Expire };
        struct Hammer
        {
            std::uint64_t gem{};
            double until{};
            [[nodiscard]] bool Recallable(std::uint64_t instance, double now) const noexcept;
            [[nodiscard]] HammerEnd Finish(double now, bool recall, bool warcry) noexcept;
        };

        // A fissure is a sampled path, not a circular aura. Its next aftershock fans out
        // to touching paths in the same scene, at most once per half second per fissure.
        struct Node { double x{}, y{}, z{}; };
        struct Trace
        {
            std::vector<Node> path;
            double radius{}, until{}, ready{};
            [[nodiscard]] bool Contains(Node point, double extra) const noexcept;
            [[nodiscard]] bool Intersects(const Trace& other) const noexcept;
        };
        [[nodiscard]] std::vector<std::size_t> Propagate(std::span<Trace> traces, Node at, double radius, double now);

        [[nodiscard]] bool LeapSample(double first, double previous, double current) noexcept;
    }
}
