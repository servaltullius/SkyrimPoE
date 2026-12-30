#pragma once

#include "core/WeaponClass.h"

#include <array>
#include <cstdint>
#include <optional>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct SkillEffectDefinition;

    namespace DaggerSkills
    {
        enum class Kind : std::uint8_t
        {
            None, Shroud, Whirl, Eclipse, Night, Assault, Knives, Vortex, Bargain
        };
        [[nodiscard]] Kind Identify(std::string_view id) noexcept;
        [[nodiscard]] bool Allows(Kind kind, WeaponClassification main, WeaponClassification off = {}) noexcept;
        [[nodiscard]] bool InPair(WeaponClassification main, WeaponClassification off) noexcept;

        // Dagger attacks resolve through an aimed lesser power so both daggers stay equipped.
        // The primary weapon multiplier and support costs are already in the slot snapshot.
        // Values below describe only independent effects/sets, not a second copy of the attack.
        struct Skill
        {
            Kind kind{};
            double range{}, radius{}, secondaryRadius{}, duration{}, shadeLife{}, stunMorePct{};
            double impaleMorePct{}, dualProjectilePct{}, fanDegrees{}, spectralFanDegrees{};
            double spectralSpeedMult{}, spectralFactor{}, additionalPerDarkness{};
            double dualHitMult{}, ambushSpeedMult{}, extraChaosPct{}, shadeFactor{}, graspFactor{}, graspRadius{};
            double remnantSeconds{}, bladeDegreesPerSec{}, bladeDurability{}, bladeNormalCost{};
            double bladeSpectralPct{}, bladePoisonPct{};
            unsigned projectiles{}, maxBlades{};
            struct Eclipse
            {
                double grace{}, lossPerSec{}, step{}, rampPct{}, gainMult{}, gloryPct{}, retainPct{};
                [[nodiscard]] bool Valid() const noexcept;
            } eclipse;
            double regenPerSec{}, countExtraPct{};

            [[nodiscard]] static std::optional<Skill> Read(const SkillEffectDefinition& def, std::uint8_t level,
                double durationMult = 1.0);
            [[nodiscard]] unsigned Count(bool dual, unsigned darkness, unsigned linkedCount) const noexcept;
        };

        // One decision per player strike, before collecting targets. A dual hit
        // belongs to the same sweep and a shade's own dash is a different skill.
        struct StrikeStep
        {
            static constexpr double kEchoDamage = .5;
            unsigned spirits{};
            bool both{}, final{}, echoShades{};
            [[nodiscard]] static unsigned Count(Kind kind, bool ambush) noexcept;
            [[nodiscard]] static StrikeStep At(Kind kind, bool ambush, bool dual, bool boosted, unsigned step) noexcept;
        };

        // The originating Shroud hit and secondary skills marked DoesNotBreakStealth
        // can land after entering stealth. Ordinary hits, including lingering blades,
        // still end it even if the attack was launched earlier.
        [[nodiscard]] constexpr bool PreservesStealth(Kind kind, bool secondary) noexcept
        {
            return kind == Kind::Shroud || kind == Kind::Knives ||
                (secondary && (kind == Kind::Night || kind == Kind::Assault));
        }

        struct Detection
        {
            double travelled{}, progress{};
            // Detection ranges are in metres. A missed scan drops contact and restarts the cone.
            [[nodiscard]] bool Advance(double dt, double distance, double height, bool unique,
                bool highAlert, bool blind, bool sprinting, bool visible) noexcept;
        };

        struct Ambush
        {
            bool hidden{};
            unsigned expended{};
            [[nodiscard]] double Damage() const noexcept { return 1.0 + 0.02 * expended; }
        };

        // SKSE reports the swing/release before damage. Keep its ambush separate
        // from direct gem attacks and from an earlier projectile still in flight.
        class WeaponContact
        {
        public:
            void Begin(Ambush ambush, bool projectile) noexcept;
            void Advance(double dt) noexcept;
            [[nodiscard]] std::optional<double> Take(bool projectile) noexcept;

        private:
            struct Pending { double seconds{}, multiplier{ 1.0 }; };
            std::array<Pending, 2> pending_{};
        };

        // KeywordPopups.Darkness, EngulfedInDarkness and EclipsePlayer. Store fractional
        // regeneration but only spend whole stacks. Contacts from the same volley share a cap.
        class Darkness
        {
        public:
            static constexpr unsigned kMax = 30;
            static constexpr unsigned kMaxImpalesPerSec = 50;

            [[nodiscard]] unsigned Current() const noexcept;
            [[nodiscard]] double Amount() const noexcept { return amount_; }
            [[nodiscard]] bool Eclipsed() const noexcept { return eclipseActive_; }
            [[nodiscard]] double DrainIn() const noexcept
            {
                return eclipseActive_ && eclipseTime_ < eclipse_.grace ? eclipse_.grace - eclipseTime_ : 0.0;
            }
            [[nodiscard]] bool Start(const Skill::Eclipse& rules) noexcept;
            void End() noexcept;
            void NewRage(unsigned rage, unsigned maximum) noexcept;
            [[nodiscard]] double Gain(double amount) noexcept;
            [[nodiscard]] double OnImpale(double now) noexcept;
            [[nodiscard]] Ambush Spend(bool hidden, double countExtraPct) noexcept;
            // Returns time under Eclipse. Shade clocks run for only the remainder of dt.
            [[nodiscard]] double Advance(double dt) noexcept;

        private:
            Skill::Eclipse eclipse_{};
            bool eclipseActive_{};
            double amount_{}, decayIn_{}, eclipseTime_{};
            std::array<double, kMaxImpalesPerSec> impaleUnlock_{};
            unsigned nextImpale_{};
        };

        struct Wounds
        {
            std::array<double, 20> until{};
            void Add(double now) noexcept;
            [[nodiscard]] double Factor(double now) const noexcept;
        };

        struct Shade
        {
            std::uint64_t serial{};
            double remaining{}, life{};
            [[nodiscard]] bool Alive() const noexcept { return remaining > 0.0 && life > 0.0; }
            [[nodiscard]] bool Intercept(double incoming) noexcept;
        };
        // Cache geometry only; stealth can end between the scan and the incoming hit.
        struct ShadeContact
        {
            double playerDistance{};
            std::array<double, 3> metres{ -1, -1, -1 };  // negative means occluded
            [[nodiscard]] bool Redirect(std::array<Shade, 3>& shades, double incoming, bool hidden) const noexcept;
        };
        // Oldest-first replacement on the fourth active shade.
        [[nodiscard]] unsigned NextShade(const std::array<Shade, 3>& shades) noexcept;

        struct Orbit
        {
            static constexpr unsigned kLimit = 50;
            struct Blade
            {
                double durability{};
                bool spectral{}, poisoned{};
                [[nodiscard]] bool Use(double cost) noexcept;
            };
            std::array<Blade, kLimit> blades{};
            [[nodiscard]] unsigned Count() const noexcept;
            [[nodiscard]] bool Create(const Skill& skill, bool spectral, bool poisoned) noexcept;
        };

        [[nodiscard]] double AttackSeconds(Kind kind, double weaponSpeed, double speedMult) noexcept;
        [[nodiscard]] double DirectionDegrees(Kind kind, unsigned shot, unsigned count, double spread) noexcept;
        [[nodiscard]] unsigned DashSegments(double length, unsigned shots, double minimum) noexcept;
        // 돌진 선에서 지금까지 나아간 거리(along)를 뺀, 이번에 더 옮길 거리. 스스로 걸어서 이미 지났으면 0이다.
        [[nodiscard]] double DashAdvance(double length, unsigned segments, unsigned segment, double along) noexcept;
        [[nodiscard]] unsigned Contacts(double oldAngle, double newAngle, double angle) noexcept;
        [[nodiscard]] bool Walkable(double z, double start, double last) noexcept;
    }
}
