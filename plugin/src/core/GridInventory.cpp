#include "core/GridInventory.h"
#include "core/Gen1Currency.h"
#include "core/Gen1ItemRecord.h"
#include <bit>

namespace SkyrimPoE::Core::Grid
{
    static_assert(std::atomic<unsigned>::is_always_lock_free && std::atomic<std::uint64_t>::is_always_lock_free);

    Role CurrencyRole(Gen1CurrencyAction action) noexcept
    {
        using enum Gen1CurrencyAction;
        if (action == Identify) return Role::Wisdom;
        if (action == Jeweller || action == Regret) return Role::Other;
        return Role::Currency;
    }

    std::uint64_t EquipmentFingerprint(const Gen1ItemRecord& record) noexcept
    {
        std::uint64_t hash = 14695981039346656037ull;
        const auto byte = [&](std::uint8_t value) { hash = (hash ^ value) * 1099511628211ull; };
        const auto number = [&](std::uint64_t value) {
            for (unsigned shift = 0; shift < 64; shift += 8) byte(static_cast<std::uint8_t>(value >> shift));
        };
        const auto string = [&](std::string_view value) {
            number(value.size());
            for (const char ch : value) byte(static_cast<std::uint8_t>(ch));
        };
        const auto rolls = [&](const std::vector<double>& values) {
            number(values.size());
            for (double value : values) number(std::bit_cast<std::uint64_t>(value));
        };
        string(record.baseId);
        byte(static_cast<std::uint8_t>(record.itemClass));
        byte(static_cast<std::uint8_t>(record.rarity));
        number(record.itemLevel);
        string(record.uniqueId);
        string(record.rareName);
        rolls(record.implicitValues);
        byte(record.charmSlots);
        number(record.affixes.size());
        for (const auto& affix : record.affixes) {
            string(affix.affixId);
            byte(static_cast<std::uint8_t>(affix.type));
            rolls(affix.values);
        }
        return hash ? hash : 1;
    }

    const Tile* Snapshot::Find(const ItemKey& key) const noexcept
    {
        auto it = std::ranges::lower_bound(tiles, Identity(key), {}, [](const Tile& t){ return Identity(t.key); });
        return it != tiles.end() && Identity(it->key) == Identity(key) ? &*it : nullptr;
    }

    void Snapshots::Publish(std::unique_ptr<Snapshot> next)
    {
        if (next) {
            std::ranges::sort(next->tiles, {}, [](const Tile& t){ return Identity(t.key); });
        }
        slots_[back_] = std::move(next);
        back_ = middle_.exchange(back_ | updated, std::memory_order_acq_rel) & indexMask;
    }

    bool DropQueue::Push(const Request& r) noexcept
    {
        const unsigned head = head_.load(std::memory_order_relaxed);
        if (head - tail_.load(std::memory_order_acquire) >= capacity) return false;
        if (AcceptedFor(r.revision)) return false;
        acceptedRevision_ = r.revision;
        entries_[head % capacity] = r;
        head_.store(head + 1, std::memory_order_release);
        return true;
    }

    bool Request::Matches(const Tile& source, const Tile& target) const noexcept
    {
        return Identity(source.key) == Identity(query.dragged) && Identity(target.key) == Identity(query.target) &&
            source.count == sourceCount && target.count == targetCount &&
            source.instance == sourceInstance && target.instance == targetInstance;
    }

    bool DropQueue::Pop(Request& out) noexcept
    {
        const unsigned tail = tail_.load(std::memory_order_relaxed);
        if (tail == head_.load(std::memory_order_acquire)) return false;
        out = entries_[tail % capacity];
        tail_.store(tail + 1, std::memory_order_release);
        return true;
    }

    bool Compatible(const HostReady* ready, std::size_t bytes) noexcept
    {
        if (!ready || bytes < sizeof(HostReady) || ready->structSize != sizeof(HostReady) ||
            ready->abiVersion != kABIVersion || !ready->services) return false;
        const auto& s = *ready->services;
        return s.structSize == sizeof(s) && s.abiVersion == kABIVersion &&
            s.RequestRebuild && s.IsMenuOpen && s.CellSpanOf && s.PartnerKind && s.PartnerRef;
    }

    DropVerdict Offer(const Snapshot* view, const DropQuery& q, DropQueue& queue) noexcept
    {
        if (!view || !view->drops) return kDropReject;
        if (q.target.owner != view->player || q.dragged.owner != view->player) return kDropReject;
        const auto* source = view->Find(q.dragged);
        if (!source || (source->role != Role::Currency && source->role != Role::Wisdom && source->role != Role::Support))
            return kDropReject;
        const auto* target = view->Find(q.target);
        if (!target) return kDropReject;
        const bool pair = (source->role == Role::Currency && target->role == Role::Gear) ||
            (source->role == Role::Wisdom && (target->role == Role::Token || target->role == Role::UnidentifiedJewel)) ||
            (source->role == Role::Support && target->role == Role::Skill && q.badgeIndex >= 0);
        if (!pair) return kDropReject;
        if (queue.Pending() || queue.AcceptedFor(view->revision) || !source->safeToDrop || !target->safeToDrop ||
            view->partnerKind == kPartnerMerchant || view->partnerKind == kPartnerPickpocket ||
            q.draggedCount < 1 || q.draggedCount > source->count ||
            !std::ranges::binary_search(target->allowedSources, Identity(source->key), {}, Identity)) return kDropBlocked;
        if (target->role == Role::Skill && !EmptyBadgeAt(target->overlay, q.badgeIndex)) return kDropBlocked;
        if (q.commit && !queue.Push({q, view->revision, view->session, source->count, target->count,
                source->instance, target->instance})) return kDropBlocked;
        return kDropAccept;
    }
}
