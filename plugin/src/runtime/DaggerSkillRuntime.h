#pragma once

#include <cstdint>
#include <string>

namespace RE { class Actor; class NiPoint3; }

namespace SkyrimPoE::Core
{
    class DataPack;
    class StatEngine;
    class SkillSystem;
    struct Config;
    struct DamagePacket;
    struct EnemyDebuffs;
    struct StatSnapshot;
}

namespace SkyrimPoE::Runtime
{
    namespace PassiveRuntime { struct HitReport; }

    namespace DaggerSkillRuntime
    {
        void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config,
            Core::SkillSystem* skills);
        void Reset();
        void Tick(double dt);

        [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats);
        [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats,
            const RE::NiPoint3& origin, const RE::NiPoint3& direction);

        struct View
        {
            bool hidden{}, eclipsed{};
            unsigned darkness{}, shades{}, blades{};
            std::uint64_t channel{};
            std::uint64_t stealthGem{}, eclipseGem{}, vortexGem{};
            double detection{}, shadeSeconds{}, drainIn{}, regenerationSeconds{};
        };
        [[nodiscard]] View GetView() noexcept;
        [[nodiscard]] bool Hidden() noexcept;
        void OnWeaponUse(std::uint64_t generation, bool projectile) noexcept;
        [[nodiscard]] double WeaponAmbushFactor(std::uint64_t generation, bool projectile = false) noexcept;
        void OnHit(const PassiveRuntime::HitReport& hit);
        void OnIncoming(std::uint64_t generation);
        // A successful minion/totem hit breaks stealth without inheriting the player's crit bonuses.
        void OnIndirectHit(std::uint64_t generation);
        void OnOtherSkill(std::uint64_t generation);
        void OnDeath(RE::Actor* target, bool playerKill, std::uint64_t generation);
        [[nodiscard]] double PoisonFactor(std::uint32_t id, std::uint64_t generation) noexcept;
        void ApplyBlind(std::uint32_t id, Core::EnemyDebuffs& debuffs) noexcept;
        [[nodiscard]] bool RedirectToShade(RE::Actor* attacker, double incoming, std::uint64_t generation);
        // Applies only to this exact direct-damage packet. A nested attack may still extract.
        [[nodiscard]] bool SkipsExtraction(const Core::DamagePacket* packet) noexcept;
        void OnExtraction(RE::Actor* target, double stored, bool spectral, std::uint64_t generation);
    }
}
