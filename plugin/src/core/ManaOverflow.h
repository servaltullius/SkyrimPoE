#pragma once

#include <algorithm>
#include <cmath>
#include <utility>

namespace SkyrimPoE::Core
{
    // Skyrim 매지카 단위. 회복 시 최대치까지는 엔진으로 보내고 초과분만 저장한다.
    // KeywordPopups.Overflow(1.0.1): 합계는 최대 마나의 150%까지다.
    class ManaOverflow
    {
    public:
        [[nodiscard]] double Extra() const noexcept { return extra_; }
        [[nodiscard]] bool HasReserved() const noexcept { return pending_ > 0 || inFlight_ > 0; }
        void ClearExtra() noexcept { extra_ = 0; }

        [[nodiscard]] double Available(double native) const noexcept
        {
            if (!std::isfinite(native)) return 0;
            return std::max(0.0, std::max(0.0, native) + extra_ - pending_ - inFlight_);
        }

        // 네이티브 주문의 기본 비용은 Skyrim이 직접 낸다. 이미 빠진 만큼만 빈칸으로 옮긴다.
        [[nodiscard]] double Refill(double native, double maximum) noexcept
        {
            if (!(maximum > 0) || !std::isfinite(native + maximum)) return 0;
            extra_ = std::min(extra_, Capacity(native, maximum));
            const auto transfer = std::min(extra_, std::max(0.0, maximum - native));
            extra_ -= transfer;
            return transfer;
        }

        [[nodiscard]] double Recover(double native, double maximum, double amountPoe, double poeMaximum,
            double recoveryMult) noexcept
        {
            if (!(maximum > 0 && amountPoe > 0 && poeMaximum > 0 && recoveryMult > 0) ||
                !std::isfinite(native + maximum + amountPoe + poeMaximum + recoveryMult)) return 0;
            const double amount = amountPoe * recoveryMult * maximum / poeMaximum;
            if (!std::isfinite(amount)) return 0;
            const auto transfer = Refill(native, maximum);
            const auto restore = std::min(amount, std::max(0.0, maximum - native - transfer));
            extra_ = std::min(Capacity(native, maximum), extra_ + (amount - restore));
            return restore + transfer;
        }

        // 초과분은 예약 순간부터 사용이 끝난다. 나머지만 다음 주 갱신까지 막아 둔다.
        void Reserve(double amount) noexcept { pending_ += NativePart(amount); }
        [[nodiscard]] double BeginSpend(double amount) noexcept
        {
            const auto debit = NativePart(amount);
            inFlight_ += debit;
            return debit;
        }
        [[nodiscard]] double BeginSettlement(double native) noexcept
        {
            // 엔진 차감 도중 재진입하면 이전 차감이 현재값에 반영됐는지 알 수 없다.
            // 이미 잡은 예약은 유지하고 바깥 차감이 끝난 뒤 정산한다.
            if (inFlight_ > 0 || !std::isfinite(native)) return 0;
            const auto debit = std::min(std::max(0.0, native), std::exchange(pending_, 0.0));
            inFlight_ += debit;
            return debit;
        }

        // ActorValue 수정 중의 재진입도 같은 매지카를 다시 예약하지 못한다.
        void EndSpend(double debit) noexcept
        {
            if (debit > 0 && std::isfinite(debit)) inFlight_ = std::max(0.0, inFlight_ - debit);
        }

    private:
        double extra_{}, pending_{}, inFlight_{};

        [[nodiscard]] static double Capacity(double native, double maximum) noexcept
        {
            // 최대치 변경 직후에는 엔진의 현재값 자체가 새 최대치를 넘을 수 있다.
            return std::max(0.0, maximum * 0.5 - std::max(0.0, native - maximum));
        }

        [[nodiscard]] double NativePart(double amount) noexcept
        {
            if (!(amount > 0) || !std::isfinite(amount)) return 0;
            const auto used = std::min(amount, extra_);
            extra_ -= used;
            return amount - used;
        }
    };
}
