#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

namespace SkyrimPoE::Core
{
    // A swing can deliver both hands and several enchantments. Only actual
    // queued tasks hold a ticket. Contacts, element pairing and echoes retain
    // a counter, never the tasks or an actor. Clearing the queue releases it.
    class NativeHitOrder
    {
        using Counter = std::atomic_uint32_t;
        struct Ailments
        {
            explicit Ailments(const std::shared_ptr<Counter>& c) : count(c) { ++*count; }
            Ailments(const Ailments&) = delete;
            Ailments& operator=(const Ailments&) = delete;
            ~Ailments() { --*count; }
            std::shared_ptr<Counter> count;
        };

    public:
        using Ticket = std::shared_ptr<const Ailments>;

        [[nodiscard]] static NativeHitOrder Track()
        {
            NativeHitOrder order;
            order.count_ = std::make_shared<Counter>(0);
            return order;
        }

        [[nodiscard]] Ticket WaitForAilments() const
        {
            if (!count_) return {};
            return std::make_shared<const Ailments>(count_);
        }
        [[nodiscard]] bool Ready() const noexcept { return !count_ || count_->load() == 0; }
        [[nodiscard]] bool Tracked() const noexcept { return !!count_; }

    private:
        std::shared_ptr<Counter> count_;
    };

    // The game thread sees a common non-zero swing ID for an engine pair.
    // Reuse its counter even if the first contact consumed the last echo stack.
    // Unknown swings stay independent. Earlier queued effects keep their copy.
    class NativeSwingOrders
    {
        struct Entry
        {
            std::uint64_t serial{};
            NativeHitOrder order;
        };
        std::array<Entry, 2> latest_{};

    public:
        [[nodiscard]] NativeHitOrder For(std::uint64_t serial, bool left, bool active)
        {
            if (!serial) return active ? NativeHitOrder::Track() : NativeHitOrder{};
            auto& hand = latest_[left];
            const auto& other = latest_[!left];
            if (hand.serial != serial) hand = { serial, {} };
            if (!hand.order.Tracked() && other.serial == serial) hand.order = other.order;
            if (active && !hand.order.Tracked()) hand.order = NativeHitOrder::Track();
            return hand.order;
        }
    };
}
