#pragma once

#include "core/SandDisk.h"
#include "core/WeaponClass.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct SkillEffectDefinition;

    namespace SwordSkills
    {
        inline constexpr std::string_view kEngage = "gem.Engage";
        inline constexpr std::string_view kEviscerate = "gem.Eviscerate";
        inline constexpr std::string_view kSandblast = "gem.Sandblast";

        // A sword is required at both ends of the Skyrim guard adaptation. A marked
        // enemy keeps its debuff when the player changes swords between actions.
        struct Blade
        {
            WeaponClassification weapon{};
            std::uint32_t form{};
            [[nodiscard]] bool Valid() const noexcept
            {
                return form && !weapon.isWarhammer && (weapon.kind == SkyrimWeaponKind::OneHandSword ||
                    weapon.kind == SkyrimWeaponKind::TwoHandSword);
            }
            [[nodiscard]] std::uint32_t PairedForm(const Blade& other) const noexcept
            {
                return Valid() && other.Valid() && weapon.kind == SkyrimWeaponKind::OneHandSword &&
                    other.weapon.kind == SkyrimWeaponKind::OneHandSword ? other.form : 0;
            }
            bool operator==(const Blade&) const noexcept = default;
        };

        enum class Delivery { Direct, Pursuit, Area };
        // Only the engine's actual contact and its paired blade can strike a neutral.
        [[nodiscard]] constexpr bool Direct(Delivery delivery) noexcept { return delivery == Delivery::Direct; }

        // 1.0.1 KeywordPopups.ParriedDebuff. Only the blocked attacker can be consumed.
        struct Parry
        {
            double until{};
            [[nodiscard]] bool Active(double now) const noexcept { return now >= 0 && now < until; }
            void Apply(double now, Blade held) noexcept;
            [[nodiscard]] double Multiplier(double now, Blade held) const noexcept;
            bool Consume(double now, Blade held) noexcept;
        };

        // The game may send more than one hit for a single swing. Latch even a failed
        // attempt so gaining a charge on that hit cannot restart the same attack.
        struct Swing
        {
            std::uint64_t instance{};
            double until{};
            bool attempted{};
            Blade blade{};
            std::uint64_t serial{};
            void Start(std::uint64_t gem, double now, Blade held, std::uint64_t order) noexcept;
            bool Try(std::uint64_t gem, double now, Blade held, std::uint64_t order) noexcept;
        };

        // Graph starts can precede the previous hand's first real contact. Keep
        // those slots separate from the revision used to abort an in-flight hit.
        class SwingHistory
        {
        public:
            struct Ticket
            {
                std::uint64_t order{}, revision{};
                bool left{}, power{}, enginePair{};

                [[nodiscard]] bool AddOtherBlade(std::uint32_t otherForm, bool dualHit) const noexcept
                {
                    return otherForm != 0 && !enginePair && !dualHit;
                }
            };

            [[nodiscard]] Ticket Begin(bool left, bool power, bool enginePair) noexcept;
            void Arm(Ticket start, std::uint64_t gem, double now, Blade held) noexcept;
            [[nodiscard]] std::optional<Ticket> Pending(bool left, bool power, double now) const noexcept;
            bool Try(Ticket hit, std::uint64_t gem, double now, Blade held) noexcept;
            [[nodiscard]] bool CanCommit(Ticket hit) const noexcept;
            [[nodiscard]] bool Commit(Ticket hit) noexcept;
            void Reset() noexcept;
            [[nodiscard]] std::uint64_t Revision() const noexcept { return revision_; }

        private:
            struct Entry
            {
                Swing swing;
                bool enginePair{};
            };
            std::array<std::array<Entry, 2>, 2> slots_{};
            std::uint64_t revision_{}, committed_{};
        };

        struct Engage
        {
            double attack{}, explosion{}, radius{}, stunMore{}, push{}, dualPush{}, dualDamage{};
            unsigned charges{};
            [[nodiscard]] static std::optional<Engage> Read(const SkillEffectDefinition& def, std::uint8_t level);
        };

        struct Eviscerate
        {
            double attack{}, radius{}, radiusPerKill{}, radiusCap{}, morePerStrike{}, speed{};
            unsigned minimum{}, perCharge{};
            std::array<unsigned, 3> extra{};
            [[nodiscard]] static std::optional<Eviscerate> Read(const SkillEffectDefinition& def, std::uint8_t level);
        };

        struct Sequence
        {
            Eviscerate skill{};
            unsigned remaining{}, strikes{}, kills{};
            double interval{}, delay{};
            // The first native blade contact is strike one and spends the charges.
            bool Start(const Eviscerate& data, unsigned charges, double attacksPerSecond) noexcept;
            void Kill(MonsterRarity rarity, bool unique) noexcept;
            [[nodiscard]] double NextDamage() const noexcept;
            [[nodiscard]] double Radius() const noexcept;
            [[nodiscard]] bool Due(double seconds) noexcept;
            void Strike() noexcept;
        };

        struct Sandblast
        {
            SandDisk disk{};
            double cost{}, gloryPerPower{}, uniqueMult{}, perMetre{}, cap{}, initialMs{};
            [[nodiscard]] static std::optional<Sandblast> Read(const SkillEffectDefinition& def,
                std::uint8_t level, double areaMult, double durationMult);
            [[nodiscard]] bool Extend(double radiusPoe) noexcept;
            [[nodiscard]] double Glory(MonsterRarity rarity, bool unique) const noexcept;
        };

        // Input heights are in game units, about 32 apart along the ground. A failed ground ray returns NaN.
        // Only the slope counts. A limit on the total climb made every long leap on a hillside fail.
        [[nodiscard]] bool Walkable(double height, double lastHeight) noexcept;
    }
}
