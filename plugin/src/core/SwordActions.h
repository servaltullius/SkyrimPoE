#pragma once

#include "core/SwordSkills.h"
#include "core/StatEngine.h"
#include "core/AilmentSystem.h"
#include "core/Warcries.h"

#include <memory>

namespace SkyrimPoE::Core::SwordSkills
{
    enum class Action : std::uint8_t
    {
        None, Dash, Shock, Winds, Gladiator, Echo, Conduit, Earthrend, Bloodied, Herald
    };
    inline constexpr std::array<std::string_view, 10> kActions{
        "", "gem.RendingDash", "gem.ShockAndAwe", "gem.SlicingWinds", "gem.GladiatorsProwess",
        "gem.EchoingStrikes", "gem.BladeConduit", "gem.Earthrend", "gem.BloodiedBlade", "gem.HeraldOfBlood"
    };
    [[nodiscard]] constexpr Action ActionOf(std::string_view id) noexcept
    {
        for (std::size_t i = 1; i < kActions.size(); ++i)
            if (id == kActions[i]) return static_cast<Action>(i);
        return Action::None;
    }

    // Geometry is in PoE units, times in seconds, and attack coefficients are factors.
    struct ActionData
    {
        Action kind{};
        double attack{}, radius{}, range{}, duration{}, minimum{}, maximum{}, bleedMore{}, stunMore{};
        double burst{}, burstRadius{}, lossPct{}, consumePct{}, lossPerSecondPct{}, windMorePct{};
        double glory{}, gloryGain{}, cooldown{}, addedTime{}, angle{}, width{}, critChance{};
        double pillarDamage{}, zapDamage{}, pillarRadius{}, chargedSeconds{}, chargedRadius{}, interval{};
        double readiedAttack{}, readiedRadius{};
        unsigned count{}, perCharge{}, extraHandHits{}, chains{}, limit{}, windStacks{};
        std::array<unsigned, 3> killCharges{};
        SandDisk disk{};
        [[nodiscard]] unsigned StrikeHits(bool paired) const noexcept;
        [[nodiscard]] unsigned StrikePortion(unsigned hitIndex) const noexcept;
        // 파워는 엔진의 휘두르는 시간을 쓰지 않으므로, 다음 공격까지 비워 둘 시간을 여기서 잰다.
        [[nodiscard]] double UseSeconds(double weaponRate, double speed) const noexcept;
        [[nodiscard]] static std::optional<ActionData> Read(const SkillEffectDefinition& def,
            std::uint8_t level, double area, double duration);
    };

    [[nodiscard]] double CullThreshold(MonsterRarity rarity, bool unique) noexcept;
    [[nodiscard]] double PrimedThreshold(MonsterRarity rarity, bool unique) noexcept;
    [[nodiscard]] unsigned DashCharges(const ActionData& data, MonsterRarity rarity, bool unique) noexcept;

    struct WindBlades
    {
        std::array<double, 10> stored{};
        double remaining{};
        void Add(double physicalHit, unsigned stacks) noexcept;
        [[nodiscard]] double Release(double morePct = 0.0) noexcept;
        [[nodiscard]] double Advance(double dt) noexcept;
    };

    // Loss is already in Skyrim health after mitigation. Spread exactly the consumed
    // fraction over its duration, without applying difficulty or attack scaling again.
    struct DashLoss
    {
        double remaining{}, amount{};
        static DashLoss From(const ActionData& data, double consumed, double maximumHealth) noexcept;
        [[nodiscard]] double Advance(double dt) noexcept;
    };

    // ChargedArcBoltsPlayer has three stored uses, recovering sequentially.
    struct BoltPool
    {
        static constexpr unsigned kMax = 3;
        unsigned available{ kMax };
        double elapsed{};
        bool Take() noexcept;
        void Advance(double dt, double cooldown) noexcept;
    };

    // A native power attack is a slam. Gem strikes must also pass the
    // Conditional restriction of KeywordPopups.Echo (notably Eviscerate).
    [[nodiscard]] bool CanEcho(bool nativePower, const SkillEffectDefinition* gem);

    // 1.0.1 KeywordPopups.AncestralBoost and Echo. The same two spirits
    // repeat the performed portions of one skill use. Contacts do not create
    // more spirits. Consecutive slashes can still hit the same enemy.
    struct AncestralEchoes
    {
        static constexpr unsigned spirits = 2;
        static constexpr double damage = 0.5;
        bool boosted{};
        unsigned lastPortion{};
        [[nodiscard]] bool Pending(unsigned portion) const noexcept { return boosted && portion > lastPortion; }
        [[nodiscard]] unsigned Take(unsigned portion) noexcept;
        [[nodiscard]] static std::size_t TargetIndex(unsigned echo, std::size_t primary, std::size_t count) noexcept;
    };

    // The buff supplies the number of echoes and their coefficient. The hit
    // retains the originating strike's penetration, hand, and action token.
    enum class EchoRole { Ordinary, PairedLeft, EngageMain };
    enum class EchoChoice { Skip, Emit, Reserve, Replace };
    [[nodiscard]] EchoChoice ChooseEcho(std::uint64_t swing, std::uint64_t last, std::uint64_t reserved,
        EchoRole role, bool active) noexcept;

    struct EchoBasis
    {
        DamagePacket beforeTarget;
        TargetAilmentHitDamage conditions;
        TargetCriticalBonus critical;
        SupportDamage support;
        std::optional<DamageTypeValues> rolls;
        double hitScale{ 1.0 }, ailmentScale{ 1.0 };
        bool checkParry{};
        [[nodiscard]] double OpeningLife(const PassiveFlags& life) const noexcept;
        void Finish(DamagePacket& hit, DamagePacket& ailments, double metres, double repeat, bool parried) const noexcept;
    };

    struct EchoOrigin
    {
        std::shared_ptr<const StatSnapshot> stats;
        SkillAilmentModifiers modifiers;
        WarcryEmpowerment warcry;
        std::optional<DamageTypeValues> penetration;
        double igniteChancePct{};
        bool native{};
        std::shared_ptr<const EchoBasis> basis;

        [[nodiscard]] static EchoOrigin Capture(std::shared_ptr<const StatSnapshot> stats,
            SkillAilmentModifiers modifiers, WarcryEmpowerment warcry, const DamageTypeValues* penetration,
            double igniteChancePct, bool native);
    };

    struct Empowerment
    {
        double remaining{};
        unsigned stacks{};
        void Activate(const ActionData& data, unsigned charges) noexcept;
        bool Advance(double dt) noexcept;
        [[nodiscard]] unsigned TakeEchoes() noexcept;
    };
}
