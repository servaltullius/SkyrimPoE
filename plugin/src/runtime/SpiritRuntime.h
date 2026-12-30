#pragma once

#include <cstdint>
#include <string>

namespace RE { class Actor; }
namespace SkyrimPoE::Core
{
    class DataPack;
    class StatEngine;
    class SkillSystem;
    struct Config;
    struct StatSnapshot;
    struct SkillBuffs;
    struct ComputedSkillStats;
    enum class MonsterRarity : std::uint8_t;
}

namespace SkyrimPoE::Runtime::PassiveRuntime { struct HitReport; }

namespace SkyrimPoE::Runtime::SpiritRuntime
{
    void Initialize(const Core::DataPack*, Core::StatEngine*, const Core::Config*, Core::SkillSystem*);
    void Reset(bool finishRecovery = false);
    void Tick(double seconds);
    void OnHit(const PassiveRuntime::HitReport&);
    void OnDeath(RE::Actor* target, bool killedByPlayer, std::uint64_t generation);
    void OnFullBreak(const Core::StatSnapshot&, Core::MonsterRarity, bool boss, std::uint64_t generation);
    void ApplyBuffs(Core::SkillBuffs&);
    struct View
    {
        unsigned plating{}, drops{};
        bool recovering{};
        double strikeWait{};
    };
    [[nodiscard]] View GetView(std::uint64_t gem);
    [[nodiscard]] bool TakeAncestral(const Core::ComputedSkillStats&, std::uint64_t generation);
    [[nodiscard]] std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot&);
    [[nodiscard]] std::string Use(std::uint8_t slot, const Core::StatSnapshot&);
}
