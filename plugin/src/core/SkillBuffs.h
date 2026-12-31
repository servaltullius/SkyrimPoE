#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace SkyrimPoE::Core
{
    // 서로 다른 깃발은 함께 받되 같은 깃발의 효과는 한 번만 받는다.
    // 젬의 원래 수치다. 오라 강도는 StatEngine에서 한 번만 곱한다.
    struct BannerBuff
    {
        double attackDamageMorePct = 0.0;
        double accuracyIncPct = 0.0;
        double attackSpeedIncPct = 0.0;
        double armourEvasionMorePct{}, movementIncPct{};
        double ailmentThresholdMorePct{}, maximumElementalResistancePct{}, flaskChargesPerMinute{};
        bool operator==(const BannerBuff&) const = default;

        [[nodiscard]] double Defences(double auraEffect) const noexcept
        {
            return 1.0 + armourEvasionMorePct * std::max(0.0, auraEffect) / 100.0;
        }

        [[nodiscard]] double Movement(double auraEffect) const noexcept
        {
            return 1.0 + movementIncPct * std::max(0.0, auraEffect) / 100.0;
        }

        void Include(const BannerBuff& other) noexcept
        {
            attackDamageMorePct = std::max(attackDamageMorePct, other.attackDamageMorePct);
            accuracyIncPct = std::max(accuracyIncPct, other.accuracyIncPct);
            attackSpeedIncPct = std::max(attackSpeedIncPct, other.attackSpeedIncPct);
            armourEvasionMorePct = std::max(armourEvasionMorePct, other.armourEvasionMorePct);
            movementIncPct = std::max(movementIncPct, other.movementIncPct);
            ailmentThresholdMorePct = std::max(ailmentThresholdMorePct, other.ailmentThresholdMorePct);
            maximumElementalResistancePct = std::max(maximumElementalResistancePct, other.maximumElementalResistancePct);
            flaskChargesPerMinute = std::max(flaskChargesPerMinute, other.flaskChargesPerMinute);
        }
    };

    // 순풍, 깃발, 공물, 징표가 능력치 계산에 넘기는 값. 하나라도 바뀔 때만 다시 계산한다.
    struct SkillBuffs
    {
        std::uint8_t tailwind = 0;
        BannerBuff banner;
        double offeringSpellDamageIncPct = 0.0;
        bool marks = false;  // 징표가 하나라도 걸려 있다. 값은 적마다 달라 맞는 순간에 그 적의 것을 읽는다
        double freezingMarkColdGainPct = 0.0;
        double swordPhysMin{}, swordPhysMax{}, swordLightningMin{}, swordLightningMax{};
        std::uint64_t platingGem{};
        unsigned platingStacks{};
        bool operator==(const SkillBuffs&) const = default;
    };

    // KeywordPopups.Tailwind: 중첩당 값이며 피격되면 모두 잃는다. 저절로 사라지는 시간은 없다.
    class Tailwind
    {
    public:
        static constexpr unsigned kMaximum = 10;
        static constexpr double kMovementSpeedPct = 1.0;
        static constexpr double kSkillSpeedPct = 2.0;
        static constexpr double kEvasionPct = 10.0;
        static constexpr double kDeflectPreventedPct = 1.0;

        void Gain(double amount) noexcept
        {
            if (std::isfinite(amount) && amount > 0.0)
                stacks_ = std::min(kMaximum, stacks_ + static_cast<unsigned>(std::min<double>(kMaximum, amount)));
        }
        void Lose() noexcept { stacks_ = 0; }
        [[nodiscard]] std::uint8_t Stacks() const noexcept { return static_cast<std::uint8_t>(stacks_); }

    private:
        unsigned stacks_ = 0;
    };

    // 은신에 들어간 순간을 한 번만 알린다. 원작에서 은신에 들어가면 주변 적이 8초 동안 경계하므로,
    // 앉았다 일어서기를 되풀이해도 그 시간 안에는 다시 세지 않는다.
    class StealthEntry
    {
    public:
        static constexpr double kRearmSeconds = 8.0;

        [[nodiscard]] bool Advance(bool hidden, double dt) noexcept
        {
            if (std::isfinite(dt) && dt > 0.0) rearm_ = std::max(0.0, rearm_ - dt);
            const bool entered = hidden && !hidden_ && rearm_ <= 0.0;
            hidden_ = hidden;
            if (entered) rearm_ = kRearmSeconds;
            return entered;
        }

    private:
        bool hidden_ = false;
        double rearm_ = 0.0;
    };

    // 적 하나에 징표 하나. 한도를 넘으면 가장 오래된 징표부터 사라진다.
    class MarkState
    {
    public:
        struct Mark
        {
            std::uint32_t actor = 0;
            double remaining = 0.0;
            double critBonusPct = 0.0;
            double elapsed = 0.0;
        };

        void Apply(std::uint32_t actor, double seconds, double critBonusPct, unsigned limit)
        {
            if (!actor || !(seconds > 0.0) || !std::isfinite(seconds) || limit == 0) return;
            Remove(actor);
            marks_.push_back({ actor, seconds, critBonusPct });
            if (marks_.size() > limit) marks_.erase(marks_.begin(), marks_.end() - limit);
        }

        void Advance(double dt)
        {
            if (!std::isfinite(dt) || !(dt > 0.0)) return;
            std::erase_if(marks_, [dt](Mark& mark) {
                mark.elapsed += dt;
                return (mark.remaining -= dt) <= 0.0;
            });
        }

        // 치명타가 징표를 발동시키면 소모한다. 소모했을 때만 참이다.
        [[nodiscard]] bool Consume(std::uint32_t actor) { return Remove(actor); }
        bool Remove(std::uint32_t actor)
        {
            return std::erase_if(marks_, [actor](const Mark& mark) { return mark.actor == actor; }) != 0;
        }
        void Clear() noexcept { marks_.clear(); }
        // 그 적에게 걸린 징표의 값. 없으면 0.
        [[nodiscard]] double CritBonusPct(std::uint32_t actor) const noexcept
        {
            const auto mark = std::ranges::find(marks_, actor, &Mark::actor);
            return mark == marks_.end() ? 0.0 : mark->critBonusPct;
        }
        [[nodiscard]] const std::vector<Mark>& All() const noexcept { return marks_; }

    private:
        std::vector<Mark> marks_;
    };

    // 소환수 제한 검사에 더할 값. 일시적 소환수는 지속 시간이 있는 소환이다. 영구 소환수를 부를 때는
    // 지금 있는 일시적 소환수가 늘어난 자리를 차지한 만큼만 돌려줘 영구 소환수의 수는 그대로 둔다.
    [[nodiscard]] inline unsigned SummonLimitBonus(double bonus, bool summoningTemporary, unsigned temporaryActive) noexcept
    {
        if (!std::isfinite(bonus) || !(bonus > 0.0)) return 0;
        const auto extra = static_cast<unsigned>(std::min(100.0, bonus));
        return summoningTemporary ? extra : std::min(extra, temporaryActive);
    }

    // 담금질을 PoE 무기의 품질로 본다. 강화하지 않은 무기는 1.0, 전설 등급은 1.6이다.
    [[nodiscard]] inline double TemperQualityPct(double maximumQualityBonus, double extraHealth) noexcept
    {
        if (!std::isfinite(extraHealth) || !(maximumQualityBonus > 0.0)) return 0.0;
        return maximumQualityBonus * std::clamp((extraHealth - 1.0) / 0.6, 0.0, 1.0);
    }
}
