#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    struct SkillEffectDefinition;
    struct GemInstance;

    inline constexpr std::string_view kWindDancerId = "gem.WindDancer";
    inline constexpr std::string_view kGhostDanceId = "gem.GhostDance";

    struct EvasiveBuffKey
    {
        std::size_t slot{};
        std::uint64_t instance{};
        std::uint8_t level{}, quality{};
        std::string signature;  // 보조와 보유 레벨. 다른 칸의 단계나 이전 보조의 반격을 물려받지 않는다.
        bool operator==(const EvasiveBuffKey&) const = default;
    };

    struct WindDancerBonus
    {
        EvasiveBuffKey key;
        unsigned stages{};
        bool operator==(const WindDancerBonus&) const = default;
    };

    struct GaleForce
    {
        double attackMultiplier{}, radiusPoe{}, knockbackMultiplier{};
    };

    struct EvasiveBuff
    {
        EvasiveBuffKey key;
        double intervalSec{};
        unsigned maxStages{};
        double esPerMinutePct{};
        double evasionMorePct{}, cooldownSec{}, attackMultiplier{}, radiusPoe{};
        double damagePerStagePct{}, areaPerStagePct{}, knockbackPerStagePct{};

        [[nodiscard]] double EvasionMultiplier(unsigned stages) const noexcept;
        [[nodiscard]] GaleForce Gale(unsigned stages) const noexcept;
    };

    // def는 품질을 적용한 팩, level은 예약 심사를 통과한 계산 레벨이다.
    [[nodiscard]] std::optional<EvasiveBuff> ReadEvasiveBuff(const SkillEffectDefinition& def,
        const GemInstance& gem, std::size_t slot, std::uint8_t level, std::uint8_t quality);

    // Skyrim은 주문 한 발의 각 피해 효과를 따로 알린다. 효과가 다시 나타나면 새 발로 취급한다.
    class EvasiveMagicHits
    {
    public:
        using Clock = std::chrono::steady_clock;
        [[nodiscard]] bool First(std::uint32_t caster, std::uint32_t spell, std::uint32_t effect, Clock::time_point now);

    private:
        struct Group
        {
            std::uint32_t caster{}, spell{};
            Clock::time_point at;
            std::vector<std::uint32_t> effects;
        };
        std::vector<Group> groups_;
    };

    class EvasiveBuffState
    {
    public:
        void Sync(const EvasiveBuff* active);
        [[nodiscard]] bool Matches(const EvasiveBuff& buff) const noexcept;
        // 혼의 춤은 주기에도 재사용 대기 회복 속도가 붙는다. 회복할 회피 비율을 반환한다.
        [[nodiscard]] double Advance(const EvasiveBuff& buff, double dt, double cooldownRecoveryIncPct) noexcept;
        // 회피나 막기, 지속 피해를 걸러낸 실제 적중에만 호출한다.
        [[nodiscard]] bool Consume(const EvasiveBuff& buff) noexcept;
        [[nodiscard]] double MeanEvasionMultiplier(const EvasiveBuff& wind, double seconds) const noexcept;
        [[nodiscard]] unsigned Stages() const noexcept { return stages_; }
        [[nodiscard]] double NextSec() const noexcept { return nextSec_; }
        [[nodiscard]] std::uint64_t Activations() const noexcept { return activations_; }
        [[nodiscard]] double RegenRemaining() const noexcept { return regenRemaining_; }

    private:
        std::optional<EvasiveBuffKey> key_;
        unsigned stages_{};
        std::uint64_t activations_{};
        double progress_{}, cooldown_{}, nextSec_{}, regenRemaining_{};
    };
}
