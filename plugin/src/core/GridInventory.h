#pragma once

#include "../../external/GridInventoryAPI/GridInventoryAPI.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <memory>
#include <optional>
#include <string_view>
#include <string>
#include <tuple>
#include <vector>

namespace SkyrimPoE::Core { struct Gen1ItemRecord; enum class Gen1CurrencyAction; }
namespace SkyrimPoE::Core::Grid
{
    using namespace GridInvAPI;
    enum class Role { Other, Currency, Wisdom, Support, Gear, Token, UnidentifiedJewel, Skill };
    Role CurrencyRole(Gen1CurrencyAction action) noexcept;
    inline auto Identity(const ItemKey& k) noexcept { return std::tuple{k.owner, k.base, k.uid}; }
    struct Tile
    {
        ItemKey key{};
        Role role{};
        std::int32_t count{};
        std::uint64_t instance{};
        bool safeToDrop{};
        std::string contentId;
        Overlay overlay{};
        std::vector<TooltipLine> lines;
        // Source rows that passed the panel preview for this target on the game thread.
        std::vector<ItemKey> allowedSources;
    };
    std::uint64_t EquipmentFingerprint(const Gen1ItemRecord& record) noexcept;

    struct Snapshot
    {
        std::uint64_t revision{};
        std::uint64_t session{};
        std::uint32_t player{}, partnerKind{};
        bool drops{};
        std::vector<Tile> tiles;
        const Tile* Find(const ItemKey& key) const noexcept;
    };

    // Single game-thread publisher, single Grid render thread. One slot belongs
    // to each thread. An exchange transfers the middle slot, including ownership
    // of its storage. The publisher can replace an unread update, never the
    // reader's front slot. Only the publisher allocates or destroys a snapshot.
    class Snapshots
    {
    public:
        template<class Fn> auto Read(Fn&& fn) const
        {
            if (middle_.load(std::memory_order_acquire) & updated) {
                front_ = middle_.exchange(front_, std::memory_order_acq_rel) & indexMask;
            }
            return fn(slots_[front_].get());
        }
        void Publish(std::unique_ptr<Snapshot> next);
    private:
        static constexpr unsigned updated = 4, indexMask = 3;
        std::array<std::unique_ptr<Snapshot>, 3> slots_;
        mutable unsigned front_{0};
        mutable std::atomic<unsigned> middle_{1};
        unsigned back_{2};
    };

    struct Request
    {
        DropQuery query{};
        std::uint64_t revision{}, session{};
        std::int32_t sourceCount{}, targetCount{};
        std::uint64_t sourceInstance{}, targetInstance{};
        bool Matches(const Tile& source, const Tile& target) const noexcept;
    };
    class DropQueue
    {
    public:
        static constexpr unsigned capacity = 16;
        bool Push(const Request& request) noexcept; // one render producer
        bool AcceptedFor(std::uint64_t revision) const noexcept { return acceptedRevision_ == revision; } // render thread only
        bool Pending() const noexcept { return tail_.load(std::memory_order_relaxed) != head_.load(std::memory_order_acquire); }
        bool Pop(Request& out) noexcept;            // one game-thread consumer
    private:
        std::array<Request, capacity> entries_{};
        std::atomic<unsigned> head_{}, tail_{};
        // Keep the accepted revision even when the game thread has popped the request.
        std::optional<std::uint64_t> acceptedRevision_;
    };

    bool Compatible(const HostReady* ready, std::size_t bytes) noexcept;
    template<class Register>
    bool HandleHostMessage(std::string_view sender, std::uint32_t type, const void* data, std::size_t size, Register registerProvider)
    {
        if (type != kMsgHostReady || sender != kHostPluginName || size < sizeof(HostReady)) return false;
        const auto* ready = static_cast<const HostReady*>(data);
        return Compatible(ready, size) && registerProvider(*ready->services);
    }
    inline bool EmptyBadgeAt(const Overlay& overlay, std::int32_t index) noexcept
    {
        return index >= 0 && index < overlay.count && index < static_cast<int>(kMaxBadges) &&
            overlay.badges[index].state == kBadgeEmpty;
    }
    DropVerdict Offer(const Snapshot* view, const DropQuery& query, DropQueue& queue) noexcept;
    inline bool IsCostumeAnchor(std::string_view plugin, std::uint32_t local) noexcept
    {
        constexpr std::string_view grid = "grid inventory.esp";
        return local >= 0x82B && local <= 0x84A &&
            std::ranges::equal(plugin, grid, [](char actual, char expected) {
                if (actual >= 'A' && actual <= 'Z') actual += 'a' - 'A';
                return actual == expected;
            });
    }
    struct RingCandidate { bool hasBit; std::uint32_t base; std::uint16_t uid; };
    // Grid's fallback without an explicit left placement. The bit holder goes
    // right and the stripped form goes left, with traversal order breaking ties.
    template<class Unit>
    struct RingSlots
    {
        struct Entry { RingCandidate key; Unit unit; };
        std::array<std::optional<Entry>, 2> worn;

        void Add(RingCandidate key, Unit unit)
        {
            for (const auto& slot : worn) {
                if (slot && (slot->unit == unit ||
                    (key.uid && slot->key.base == key.base && slot->key.uid == key.uid))) return;
            }
            const auto preferred = key.hasBit ? 0 : 1;
            if (!worn[preferred]) worn[preferred] = Entry{key, unit};
            else if (!worn[1 - preferred]) worn[1 - preferred] = Entry{key, unit};
        }

        void Settle()
        {
            if (!worn[0] && worn[1]) {
                worn[0].swap(worn[1]);
            }
        }
    };
}
