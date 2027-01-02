#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace SkyrimPoE::Core
{
    enum class InfusionKind : std::uint8_t { Fire, Cold, Lightning, Verisium, Count };
    template <class T>
    using PerInfusion = std::array<T, static_cast<std::size_t>(InfusionKind::Count)>;
    [[nodiscard]] constexpr std::size_t Index(InfusionKind kind) noexcept { return static_cast<std::size_t>(kind); }

    // 게임 표 keywordpopups의 ElementalInfusion·VerisiumInfusion: 20초 또는 소모할 때까지 유지, 종류별 기본 최대 3개.
    inline constexpr double kInfusionSeconds = 20.0;
    inline constexpr std::uint8_t kBaseMaximumInfusions = 3;

    struct InfusionRules
    {
        // 패시브·장비가 더한 최대치. 베리시움은 따로 늘지 않고 원소 셋 중 가장 큰 최대치를 쓴다.
        std::array<std::uint8_t, 3> additionalMaximum{};
        double durationIncPct = 0.0;
        double keepChancePct = 0.0;       // 소모한 것으로 치면서 주입을 남길 확률
        double duplicateChancePct = 0.0;  // 주울 때 같은 종류를 하나 더 얻을 확률
        bool gainsDifferentKind = false;  // 주울 때 다른 종류도 하나 얻음(#42522)
        bool powerChargeOnConsume = false;
        bool equilibrium = false;         // 원소 평형(#46742): 화염→번개, 번개→냉기, 냉기→화염 잔류물
        // 원소 착취가 켜져 있을 때 상태 이상이 잔류물을 남길 확률. 화염=점화, 냉기=동결, 번개=감전
        std::array<double, 3> remnantChancePct{};

        [[nodiscard]] std::uint8_t Maximum(InfusionKind kind) const noexcept
        {
            const auto extra = Index(kind) < additionalMaximum.size() ? additionalMaximum[Index(kind)]
                : *std::ranges::max_element(additionalMaximum);
            return static_cast<std::uint8_t>(std::min<unsigned>(kBaseMaximumInfusions + extra, 15));
        }

        [[nodiscard]] InfusionKind RemnantFor(InfusionKind created) const noexcept
        {
            if (!equilibrium) return created;
            switch (created) {
            case InfusionKind::Fire: return InfusionKind::Lightning;
            case InfusionKind::Lightning: return InfusionKind::Cold;
            case InfusionKind::Cold: return InfusionKind::Fire;
            default: return created;
            }
        }
    };

    // 시각은 모두 Reset 사이에서 줄지 않는 하나의 게임 시계(초)다. roll은 0 이상 100 미만의 난수를 낸다.
    class ElementalInfusions
    {
    public:
        // 하나를 얻는다. 그 종류가 가득 찼으면 얻지 못한다.
        [[nodiscard]] bool Grant(InfusionKind kind, double now, const InfusionRules& rules)
        {
            if (!std::isfinite(now)) return false;
            Expire(now, rules);
            auto& infusions = expiresAt_[Index(kind)];
            if (infusions.size() >= rules.Maximum(kind)) return false;
            infusions.push_back(now + kInfusionSeconds * std::max(0.0, 1.0 + rules.durationIncPct / 100.0));
            return true;
        }

        // 잔류물 하나를 줍는다. 잔류물의 종류가 가득 찼으면 줍지 않는다(잔류물은 바닥에 남는다).
        template <class Roll>
        [[nodiscard]] bool Collect(InfusionKind kind, double now, const InfusionRules& rules, Roll&& roll)
        {
            if (!Grant(kind, now, rules)) return false;
            if (rules.duplicateChancePct > 0.0 && roll() < rules.duplicateChancePct) (void)Grant(kind, now, rules);
            if (rules.gainsDifferentKind && Index(kind) < 3) {
                const auto step = roll() < 50.0 ? 1u : 2u;
                (void)Grant(static_cast<InfusionKind>((Index(kind) + step) % 3), now, rules);
            }
            return true;
        }

        [[nodiscard]] std::uint8_t Count(InfusionKind kind, double now, const InfusionRules& rules) noexcept
        {
            Expire(now, rules);
            return static_cast<std::uint8_t>(expiresAt_[Index(kind)].size());
        }

        // Consume이 낼 것이 있는지. 베리시움은 모든 종류를 대신한다.
        [[nodiscard]] bool Holds(InfusionKind wanted, double now, const InfusionRules& rules) noexcept
        {
            return Count(wanted, now, rules) > 0 || Count(InfusionKind::Verisium, now, rules) > 0;
        }

        // 스킬 한 번의 발생이 원하는 종류 하나를 소모한다. 반복·재발생은 저마다 따로 부른다.
        // 그 종류를 먼저 쓰고, 없으면 베리시움으로 대신한다. 실제로 낸 종류를 돌려준다.
        template <class Roll>
        [[nodiscard]] std::optional<InfusionKind> Consume(InfusionKind wanted, double now, const InfusionRules& rules, Roll&& roll)
        {
            if (!std::isfinite(now)) return std::nullopt;
            Expire(now, rules);
            for (const auto kind : { wanted, InfusionKind::Verisium }) {
                auto& infusions = expiresAt_[Index(kind)];
                if (infusions.empty()) continue;
                // 가장 먼저 끝날 주입부터 쓴다. 얻은 순서와 끝나는 순서는 지속 시간이 바뀌면 다를 수 있다.
                if (!(rules.keepChancePct > 0.0 && roll() < rules.keepChancePct))
                    infusions.erase(std::ranges::min_element(infusions));
                return kind;
            }
            return std::nullopt;
        }

        void Reset() noexcept
        {
            for (auto& infusions : expiresAt_) infusions.clear();
        }

    private:
        void Expire(double now, const InfusionRules& rules) noexcept
        {
            if (!std::isfinite(now)) return;
            for (std::size_t i = 0; i < expiresAt_.size(); ++i) {
                auto& infusions = expiresAt_[i];
                std::erase_if(infusions, [now](double expiry) { return expiry <= now; });
                const std::size_t maximum = rules.Maximum(static_cast<InfusionKind>(i));
                while (infusions.size() > maximum) infusions.erase(std::ranges::min_element(infusions));
            }
        }

        PerInfusion<std::vector<double>> expiresAt_{};
    };
}
