#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace SkyrimPoE::Core
{
    enum class ChargeKind : std::uint8_t { Endurance, Frenzy, Power, Count };
    template <class T>
    using PerCharge = std::array<T, static_cast<std::size_t>(ChargeKind::Count)>;
    [[nodiscard]] constexpr std::size_t Index(ChargeKind kind) noexcept { return static_cast<std::size_t>(kind); }

    // 게임 표 keywordpopups의 Charges: 그 자체의 효과는 없고, 15초 유지, 같은 종류를 얻으면 갱신, 종류별 최대 3개.
    inline constexpr double kChargeSeconds = 15.0;
    inline constexpr int kBaseMaximumCharges = 3;

    struct ChargePassives
    {
        double durationIncPct = 0.0;
        double additionalChancePct = 0.0;  // 얻을 때 하나 더 얻을 확률
        double fillChancePct = 0.0;        // 얻는 대신 최대까지 채울 확률
    };

    // 지속되는 충격: 꽂은 스킬이 강한 기절을 걸 때 얻는 인내 충전.
    struct HeavyStunCharges
    {
        double chancePct = 0.0;
        double uniqueCount = 0.0;

        HeavyStunCharges& operator+=(const HeavyStunCharges& other) noexcept
        {
            chancePct += other.chancePct;
            uniqueCount += other.uniqueCount;
            return *this;
        }
    };

    struct ChargeParameters
    {
        PerCharge<std::uint8_t> maximum{ kBaseMaximumCharges, kBaseMaximumCharges, kBaseMaximumCharges };
        PerCharge<ChargePassives> passives{};
        PerCharge<ChargeKind> gain{ ChargeKind::Endurance, ChargeKind::Frenzy, ChargeKind::Power };  // 공명
        double keepChancePct = 0.0;       // 소모한 것으로 치면서 충전을 남길 확률
        double combatFrenzySeconds = 0.0; // 전투 격분의 최소 간격. 0이면 꺼짐
        double combatFrenzyExtraChancePct = 0.0;  // 전투 격분이 하나 더 줄 확률(젬 품질)
        double regulationSeconds = 0.0;   // 충전 제어가 하나씩 소모하는 간격. 0이면 꺼짐
    };

    class ChargePool
    {
    public:
        // roll은 0 이상 100 미만의 난수를 낸다. 실제로 얻은 종류를 돌려준다(공명이 종류를 바꾼다).
        template <class Roll>
        ChargeKind Gain(ChargeKind source, unsigned amount, const ChargeParameters& rules, Roll&& roll,
            double sourceExtraChancePct = 0.0, bool blockFrenzy = false)
        {
            const auto kind = rules.gain[Index(source)];
            // A multi-strike forbids gaining Frenzy after Resonance changes the destination.
            if (blockFrenzy && kind == ChargeKind::Frenzy) return ChargeKind::Count;
            const auto maximum = rules.maximum[Index(kind)];
            if (amount == 0 || maximum == 0) return ChargeKind::Count;
            const auto& passives = rules.passives[Index(kind)];
            const double extraChancePct = passives.additionalChancePct + sourceExtraChancePct;
            unsigned total = amount;
            if (passives.fillChancePct > 0.0 && roll() < passives.fillChancePct) {
                total = maximum;
            } else if (extraChancePct > 0.0) {
                for (unsigned i = 0; i < amount; ++i) total += roll() < extraChancePct;
            }
            auto& stack = stacks_[Index(kind)];
            if (stack.count == 0) stack.regulationElapsed = 0.0;
            stack.count = static_cast<std::uint8_t>(std::min<unsigned>(maximum, stack.count + total));
            stack.remaining = kChargeSeconds * std::max(0.0, 1.0 + passives.durationIncPct / 100.0);
            return kind;
        }

        // 적을 얼리거나 고정한 순간. 간격이 남았으면 얻지 않는다.
        template <class Roll>
        ChargeKind GainFromCombatFrenzy(const ChargeParameters& rules, Roll&& roll, bool blockFrenzy = false)
        {
            if (rules.combatFrenzySeconds <= 0.0 || frenzyCooldown_ > 0.0) return ChargeKind::Count;
            if (blockFrenzy && rules.gain[Index(ChargeKind::Frenzy)] == ChargeKind::Frenzy) return ChargeKind::Count;
            frenzyCooldown_ = rules.combatFrenzySeconds;
            return Gain(ChargeKind::Frenzy, 1, rules, roll, rules.combatFrenzyExtraChancePct);
        }

        template <class Roll>
        bool Consume(ChargeKind kind, const ChargeParameters& rules, Roll&& roll)
        {
            auto& stack = stacks_[Index(kind)];
            if (stack.count == 0) return false;
            if (rules.keepChancePct <= 0.0 || roll() >= rules.keepChancePct) --stack.count;
            return true;
        }

        // A retained charge still counts once. Re-reading the stack in a while loop could never terminate.
        template <class Roll>
        unsigned ConsumeAll(ChargeKind kind, const ChargeParameters& rules, Roll&& roll)
        {
            const unsigned initial = stacks_[Index(kind)].count;
            for (unsigned i = 0; i < initial; ++i) (void)Consume(kind, rules, roll);
            return initial;
        }

        // 시간을 흘리고, 충전 제어가 이번에 소모한 종류별 수를 돌려준다. 주기는 그 종류의 충전을 처음 얻은 때부터 센다.
        template <class Roll>
        PerCharge<unsigned> Advance(double seconds, const ChargeParameters& rules, Roll&& roll)
        {
            PerCharge<unsigned> consumed{};
            if (!std::isfinite(seconds) || seconds < 0.0) return consumed;
            frenzyCooldown_ = std::max(0.0, frenzyCooldown_ - seconds);
            // 이만큼은 같은 순간으로 본다. 없으면 소모와 만료의 순서가 갱신을 나눈 방법의 반올림으로 갈린다.
            constexpr double kSameMoment = 1e-6;
            for (std::size_t i = 0; i < stacks_.size(); ++i) {
                auto& stack = stacks_[i];
                stack.count = std::min(stack.count, rules.maximum[i]);
                if (rules.regulationSeconds > 0.0) {
                    stack.regulationElapsed += seconds;
                    // 한 갱신 안에서 충전이 만료되기 전에 돌아온 소모만 센다. 같은 순간이면 만료가 먼저다.
                    while (stack.count > 0 && stack.regulationElapsed >= rules.regulationSeconds &&
                        seconds - (stack.regulationElapsed - rules.regulationSeconds) < stack.remaining - kSameMoment) {
                        stack.regulationElapsed -= rules.regulationSeconds;
                        consumed[i] += Consume(static_cast<ChargeKind>(i), rules, roll);
                    }
                } else {
                    stack.regulationElapsed = 0.0;
                }
                stack.remaining -= seconds;
                if (stack.remaining <= kSameMoment) stack.count = 0;
            }
            return consumed;
        }

        [[nodiscard]] PerCharge<std::uint8_t> Counts() const noexcept
        {
            return { stacks_[0].count, stacks_[1].count, stacks_[2].count };
        }

    private:
        struct Stack
        {
            std::uint8_t count = 0;
            double remaining = 0.0;
            double regulationElapsed = 0.0;
        };
        PerCharge<Stack> stacks_{};
        double frenzyCooldown_ = 0.0;
    };
}
