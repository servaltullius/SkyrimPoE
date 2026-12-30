#pragma once

#include "core/Types.h"
#include "core/WeaponPassives.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    struct SkillEffectDefinition;
    struct SkillResourceCost;
    class BowMarks;
    class DataPack;
    struct StatSnapshot;
    struct ComputedSkillStats;

    namespace Retinue
    {
        inline constexpr std::string_view kSwarm = "gem.RavenousSwarm";
        inline constexpr std::string_view kMage = "gem.SkeletalStormMage";
        inline constexpr std::string_view kOffering = "gem.PainOffering";
        inline constexpr std::string_view kPounce = "gem.Pounce";

        enum class Kind { Swarm, Mage, Spike, Wolf };

        // Local Skyrim distances. Try the two flanks first, then the corridor
        // axis and sides. The world must approve each route before use.
        struct MageFormation
        {
            struct Offset { float forward{}, side{}; };
            static constexpr unsigned kCount = 24;
            [[nodiscard]] static Offset Post(std::uint64_t id, unsigned index) noexcept;
            [[nodiscard]] static bool Clear(float dx, float dy, float dz) noexcept;
        };

        enum class CompanionHit { Basic, Leap, Storm };

        struct SlamSupports
        {
            double aftershockPct{}, areaIncPct{}, boostInterval{}, boostDamage{ 1 }, boostAreaIncPct{};
            [[nodiscard]] static SlamSupports Read(const SkillSlot& slot, const DataPack& pack,
                const StatSnapshot* requirements);
        };

        struct Slam
        {
            double damage{ 1 };
            unsigned echoes{};
            bool boosted{}, avatarFire{}, directional{};
            // Fixed offsets from the landing in PoE distance units, independent of the area modifiers.
            struct Offset { float forward{}, side{}; };
            static constexpr std::array<Offset, 3> kDirections{ Offset{ 28, 0 }, Offset{ 0, 28 }, Offset{ 0, -28 } };
            [[nodiscard]] double Radius(double base, const ComputedSkillStats& skill, bool aftershock = false) const noexcept;
            [[nodiscard]] static Slam Resolve(const SlamSupports& supports, const StatSnapshot& stats,
                SlamSequence::Result sequence, bool mace, bool rally, bool empowered, double rollPct) noexcept;
        };

        struct Hands
        {
            std::array<std::uint32_t, 2> forms{};
            std::array<InventoryItemKey, 2> keys{};
            bool operator==(const Hands&) const noexcept = default;
        };

        // A paid leap has one mark opportunity. Changing the socket cancels it,
        // even if the replacement would otherwise be a valid (or free) mark.
        enum class MarkAction { None, Predator, Socket };
        struct MarkTrigger
        {
            std::uint64_t socket{};
            bool resolved{};
            [[nodiscard]] MarkAction Resolve(bool hit, std::uint64_t currentSocket, bool eligible,
                double cooldown, const SkillResourceCost& cost, double mana, double life) noexcept;
        };

        struct PredatorMark
        {
            std::uint32_t id{};
            std::uint64_t gem{};
            unsigned wolves{};
            double expires{}, taken{};
            [[nodiscard]] bool Matches(std::uint32_t actor) const noexcept { return id && actor == id; }
            void ReplaceBowMark(BowMarks& marks) const;
            void ReplacedBy(std::uint32_t actor) noexcept;
        };

        struct Attack
        {
            double low{}, high{}, seconds{}, criticalPct{}, criticalBonusPct{};
            [[nodiscard]] double Roll(double uniform, double critRoll) const noexcept;
        };

        struct Skill
        {
            Kind kind{};
            unsigned limit{ 1 }, chains{}, extraRare{}, extraUnique{};
            double life{}, shield{}, speed{}, reach{}, radius{}, duration{}, interval{};
            Attack attack{}, storm{};
            double shockMore{}, chainDistance{}, reviveSec{}, stormRadius{}, stormDuration{}, stormCooldown{};
            double armourBreak{}, speedInc{}, damageInc{}, markDelay{}, perEnemy{}, cap{}, leapRadius{}, leapCooldown{}, leapDelay{};
            double addedTime{}, minimumTime{};
            [[nodiscard]] double RollHit(CompanionHit hit, double uniform, double critRoll, double areaDamage) const noexcept;
            [[nodiscard]] double PounceTime(double attackRate, double attackSpeedFactor) const noexcept;
            [[nodiscard]] double MarkIncrease(unsigned enemies) const noexcept;
            [[nodiscard]] static std::optional<Skill> Read(const SkillEffectDefinition& def, std::uint8_t level);
        };

        // Damage and life here are both in PoE units. Expired bodies never absorb overflow.
        struct Health
        {
            double life{}, shield{}, untouched{};
            [[nodiscard]] bool Alive() const noexcept { return life > 0; }
            [[nodiscard]] bool Hit(double amount) noexcept;
            void Recover(const Skill& skill, double dt) noexcept;
        };

        // All reviving skeletons share a single timer (1.0.1 KeywordPopups/Reviving).
        struct Revivals
        {
            unsigned deaths{};
            double remaining{};
            void Lost(double maxSeconds, std::uint64_t instance = 0);
            [[nodiscard]] bool Waiting(std::uint64_t instance) const noexcept;
            [[nodiscard]] bool Advance(double dt) noexcept;

        private:
            std::vector<std::uint64_t> pending_;
        };

        // Fractions along attacker -> player. Swarms are untargetable and cannot intercept.
        [[nodiscard]] std::optional<double> Interception(Kind kind, double along, double side,
            double height, double length) noexcept;
    }
}
