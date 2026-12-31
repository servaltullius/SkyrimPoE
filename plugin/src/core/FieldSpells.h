#pragma once

#include "core/DataPack.h"

#include <array>
#include <optional>
#include <string_view>
#include <unordered_map>

namespace SkyrimPoE::Core
{
    struct StatSnapshot;
    struct ComputedSkillStats;
    struct TriggeredSpellCast;
    struct DamagePacket;

    enum class FieldKind : std::uint8_t
    {
        None, Contagion, Tornado, Comet, Entangle, Orb, Wall, Thunderstorm, LivingBomb, Firestorm, Tempest,
        Blasphemy, Withering, Conflux
    };

    [[nodiscard]] constexpr FieldKind FieldKindOf(std::string_view id) noexcept
    {
        if (id == "gem.Contagion") return FieldKind::Contagion;
        if (id == "gem.Tornado") return FieldKind::Tornado;
        if (id == "gem.Comet") return FieldKind::Comet;
        if (id == "gem.Entangle") return FieldKind::Entangle;
        if (id == "gem.OrbOfStorms") return FieldKind::Orb;
        if (id == "gem.FrostWall") return FieldKind::Wall;
        if (id == "gem.Thunderstorm") return FieldKind::Thunderstorm;
        if (id == "gem.LivingBomb") return FieldKind::LivingBomb;
        if (id == "gem.Firestorm") return FieldKind::Firestorm;
        if (id == "gem.ManaTempest") return FieldKind::Tempest;
        if (id == "gem.Blasphemy") return FieldKind::Blasphemy;
        if (id == "gem.WitheringPresence") return FieldKind::Withering;
        if (id == "gem.ElementalConflux") return FieldKind::Conflux;
        return FieldKind::None;
    }

    [[nodiscard]] constexpr bool IsPlacedSpell(FieldKind kind) noexcept
    {
        return kind >= FieldKind::Contagion && kind <= FieldKind::Tempest;
    }

    struct FieldSpell
    {
        FieldKind kind{};
        double radius{}, secondaryRadius{}, duration{}, secondaryDuration{}, period{}, delay{};
        unsigned limit{ 1 };

        // 소스의 반경·피해는 시전마다 달라진다. 아래 값은 반복·주입으로 바뀌기 전의 규칙이다.
        double dotPerSec{}, decayPerSec{}, elementalPerSec{}, spreadMorePct{}, spreadCapPct{};
        unsigned extraTargets{}, poisonTargets{};
        double pullPct{}, slowPct{}, failedPullCooldown{}, movePct{};
        double backstepRange{}, extraEchoPct{};
        double vineDuration{}, vineSlowPct{}, overgrownRatePct{}, extraFissurePct{};
        unsigned vines{}, extraVines{};
        double chainRange{}, nearFraction{}, farFraction{};
        unsigned strikes{};
        double wallLength{}, crystalLife{}, earlyDamagePct{};
        double shockMorePct{}, freezeMorePct{}, variance{}, prevention{};
        unsigned maxTargetLevel{};
        double thresholdPct{}, igniteMorePct{};
        double firstFall{}, fireRadiusBonus{}, fireFrequencyPct{}, fireDamagePct{};
        double manaPercentPerMinute{}, lifePercentPerMinute{}, drainAddedPct{}, lightningGainPct{}, linger{};
        unsigned splits{};
        double curseFactor{}, confluxMorePct{};

        [[nodiscard]] double SpreadMultiplier(unsigned hops) const noexcept;
        [[nodiscard]] bool OrbExpired(double elapsed, unsigned hits) const noexcept
        {
            return kind == FieldKind::Orb && (elapsed >= duration || hits >= strikes);
        }
        [[nodiscard]] bool CrystalActive(double elapsed) const noexcept
        {
            return elapsed >= delay && elapsed < duration;
        }
        [[nodiscard]] double CrystalMultiplier(double elapsed, bool destroyedByCaster) const noexcept;
        [[nodiscard]] double StormInterval(bool fire, double varianceRoll) const noexcept;
    };

    [[nodiscard]] std::optional<FieldSpell> ReadFieldSpell(const DataPack& pack, const GemInstance& gem,
        const StatSnapshot& stats, const ComputedSkillStats& slot);

    // 결정의 바닥 중심에 대한 상대 좌표. 프레임 사이에 통과해도 적중한다.
    [[nodiscard]] bool CrossesCrystal(const std::array<double, 3>& from, const std::array<double, 3>& to) noexcept;
    // 방벽이 솟은 선에 선 적을 seconds 동안 밀어낼 거리. across는 벽에서 시전 방향으로 잰 자리다.
    // 가운데쯤에 섰으면 시전자의 반대쪽으로 밀린다. 이미 비켜 서 있으면 0이다.
    [[nodiscard]] double WallShove(double across, double seconds) noexcept;

    struct Contagion
    {
        FieldSpell rules;
        unsigned hops{};
        double remaining{}, unspent{}, decay{}, pendingDamage{};
        [[nodiscard]] double Magnitude() const noexcept { return rules.dotPerSec * rules.SpreadMultiplier(hops); }
        // Decay는 피해가 아니다. 전염에 딸린 누적량을 이 시전의 한 지속시간 기준으로 표시한다.
        [[nodiscard]] double DecayFraction() const noexcept;
        [[nodiscard]] bool Reapply(const FieldSpell& incoming, unsigned depth) noexcept;
        [[nodiscard]] bool Advance(double seconds, double interval) noexcept;
    };

    struct WitherStacks
    {
        // KeywordPopups.Withered: 각 중첩이 따로 만료되고 10개가 한도다.
        std::array<double, 10> time{};
        void Advance(double elapsed) noexcept;
        void Apply(double duration) noexcept;
        [[nodiscard]] unsigned Count() const noexcept;
        [[nodiscard]] double TakenPct(double magnitudeIncPct, double existingPct) const noexcept;
    };

    struct FieldClock
    {
        double elapsed{}, next{};
        unsigned fired{};
        // 늦은 프레임은 지나온 시간만 계산한다. 만료 뒤의 타격은 예약하지 않는다.
        [[nodiscard]] double Advance(double dt, double duration) noexcept;
        [[nodiscard]] bool Due(double interval, double duration) noexcept;
    };

    struct StormTargetWindow
    {
        double when{}, delay{};
        std::unordered_map<std::uint32_t, double> next;

        [[nodiscard]] bool Ready(std::uint32_t id) const noexcept
        {
            const auto it = next.find(id);
            return it == next.end() || when + 1e-9 >= it->second;
        }
        void Record(std::uint32_t id) { next[id] = when + delay; }
    };

    struct TempestCost
    {
        struct Payment
        {
            double mana{}, life{}, expiredFor{};
            bool active{};
        };
        double additionalPerSecond{};
        void Add(double paidMana, double drainPct) noexcept;
        [[nodiscard]] Payment Settle(const StatSnapshot& stats, const ComputedSkillStats& slot,
            double baseMagicka, double maxHealth, double availableMana, double availableLife, double seconds) const noexcept;
    };

    // 원본 주문에서 한 번 지불한 시전 정보와, 각 투사체가 이어받을 강화 정보를 구분한다.
    // 후속 발에는 비용·보주 요청을 실을 수 없다.
    struct NativeTempest
    {
        std::uint64_t generation{}, epoch{}, binding{};
        double lightningPct{};
        unsigned splits{};
        [[nodiscard]] bool Matches(std::uint64_t current, std::uint64_t scene, std::uint64_t instance) const noexcept
        {
            return binding && binding == instance && generation == current && epoch == scene && lightningPct > 0;
        }
    };

    struct NativeFieldCast
    {
        NativeTempest bonus;
        double mana{};
        std::uint64_t tempest{}, orb{};
        bool consumed{};
        // 결정 302·410. 손 시전만 받으며 집중 비용·배율 감소분은 Skyrim 경로에 그대로 둔다.
        [[nodiscard]] static double PaidMana(bool bound, bool manual, bool fireAndForget,
            double base, double dual, double support) noexcept;
        [[nodiscard]] bool Take(std::uint64_t current, std::uint64_t scene, std::uint64_t instance) noexcept;
    };

    void AddTempestLightning(DamagePacket& hit, double lightningGainPct) noexcept;

    // 주문이 실제로 지불한 마나에만 반응한다. 각 피해원과 상태 이상 기준을 함께 갱신한다.
    void EmpowerWithTempest(TriggeredSpellCast& cast, double lightningGainPct, unsigned splits) noexcept;
}
