#pragma once

#include "core/Types.h"

#include <cstdint>

namespace SkyrimPoE::Core
{
    enum class CurrencySpendStep
    {
        Done,
        Debit,
        Identity,
        Store
    };

    struct CurrencySpendResult
    {
        CurrencySpendStep stoppedAt = CurrencySpendStep::Done;
        std::int64_t debited = 0;
        bool refunded = false;  // 멈췄을 때 뺀 화폐를 모두 돌려줬는지
        InventoryItemKey key;
    };

    // 화폐 하나로 장비를 바꾸는 순서. 차감이 확인되기 전에는 장비에 번호를 붙이거나 묶음에서 떼어 내지 않고,
    // 기록을 저장하지 못하면 붙인 번호를 뗀다(forget). 번호만 남은 장비는 화면이 고른 "번호 없는 장비"에서 빠져서,
    // 다시 누르면 같은 종류의 다른 장비가 바뀐다.
    template <class Debit, class Refund, class Identify, class Store, class Forget>
    [[nodiscard]] CurrencySpendResult SpendCurrencyOnItem(
        Debit&& debit, Refund&& refund, Identify&& identify, Store&& store, Forget&& forget)
    {
        CurrencySpendResult result;
        const auto stop = [&](CurrencySpendStep step) {
            result.stoppedAt = step;
            result.refunded = refund(result.debited);
            return result;
        };
        result.debited = debit();
        if (result.debited != 1) return stop(CurrencySpendStep::Debit);
        result.key = identify();
        if (!result.key.IsValid()) return stop(CurrencySpendStep::Identity);
        if (!store(result.key)) {
            forget();
            return stop(CurrencySpendStep::Store);
        }
        return result;
    }
}
