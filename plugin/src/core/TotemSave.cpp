#include "core/TotemSave.h"

#include "core/SaveGeneration.h"

#include <bit>
#include <cmath>
#include <cstring>
#include <span>
#include <type_traits>
#include <unordered_set>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr std::uint32_t kPlayer = 0x14;
        constexpr bool DynamicActor(std::uint32_t id)
        {
            return (id >> 24) == 0xFF && id != 0xFFFFFFFFu && id != 0xFF000000u;
        }

        // Fixed-width, little-endian scalars only. No native structs, padding, enum, bool or pointer bytes.
        static_assert(std::endian::native == std::endian::little && sizeof(float) == 4 && sizeof(double) == 8);
        struct Writer
        {
            std::vector<std::uint8_t> bytes;
            template<class T>
            bool Field(T value)
            {
                static_assert(std::is_arithmetic_v<T> && !std::is_same_v<T, bool>);
                auto raw = std::bit_cast<std::array<std::uint8_t, sizeof(T)>>(value);
                bytes.insert(bytes.end(), raw.begin(), raw.end());
                return true;
            }
        };
        struct Reader
        {
            std::span<const std::uint8_t> bytes;
            template<class T>
            bool Field(T& value)
            {
                if (bytes.size() < sizeof(T)) return false;
                std::memcpy(&value, bytes.data(), sizeof(T));
                bytes = bytes.subspan(sizeof(T));
                return true;
            }
        };

        // One layout for both directions. A record captures committed actors only; pending placement
        // tokens and player-shot ids are world-local and must never resume after a load.
        template<class Archive>
        bool Fields(Archive& ar, TotemWorldSave& world)
        {
            auto& state = world.state;
            auto pending = static_cast<std::uint32_t>(world.pending.size());
            if (!ar.Field(world.selection) || !ar.Field(state.count) || !ar.Field(state.recentSeconds) ||
                !ar.Field(pending) || state.count > kMaxTotems || pending > kMaxPendingTotems) return false;
            for (std::size_t i = 0; i < state.count; ++i) {
                auto& t = state.entries[i];
                auto kind = static_cast<std::uint8_t>(t.kind);
                if (!ar.Field(t.id) || !ar.Field(t.owner) || !ar.Field(t.source) || !ar.Field(kind) ||
                    !ar.Field(t.position.x) || !ar.Field(t.position.y) || !ar.Field(t.position.z) ||
                    !ar.Field(t.life) || !ar.Field(t.maxLife) || !ar.Field(t.remaining) || !ar.Field(t.mana) ||
                    !ar.Field(t.cooldown) || !ar.Field(t.age) || !ar.Field(t.grace) || !ar.Field(t.placementMana) ||
                    !ar.Field(t.spirit) || !ar.Field(t.paidPower) || !ar.Field(t.paidEndurance) ||
                    !ar.Field(world.refs[i]) || !ar.Field(world.cells[i])) return false;
                t.kind = static_cast<TotemKind>(kind);
                t.spentEndurance = t.paidEndurance > 0;
            }
            world.pending.resize(pending);
            for (auto& id : world.pending)
                if (!ar.Field(id)) return false;
            return true;
        }

        bool Valid(const TotemWorldSave& world)
        {
            if (world.selection > static_cast<unsigned>(TotemKind::Count) ||
                world.pending.size() > kMaxPendingTotems || world.state.count > kMaxTotems) return false;
            // Share the exact runtime checks for token uniqueness, health, grace, clocks and charge ranges.
            TotemState probe;
            if (!probe.Restore(world.state, {}, kPlayer, 0)) return false;
            std::unordered_set<std::uint32_t> actors;
            for (std::size_t i = 0; i < world.state.count; ++i) {
                const auto& t = world.state.entries[i];
                const auto ref = world.refs[i];
                if (!world.cells[i] || world.cells[i] == 0xFFFFFFFFu || t.source == 0xFFFFFFFFu ||
                    t.age + t.remaining > 60 || t.Alive() != (ref != 0) ||
                    (ref && (!DynamicActor(ref) || !actors.insert(ref).second))) return false;
                // A current reservation may change with a passive refund. The original debit cannot.
                const auto required = t.placementMana && (t.kind == TotemKind::Spell || t.kind == TotemKind::Warrior) ? 3u : 0u;
                if (t.paidPower + t.paidEndurance != required || (t.kind != TotemKind::Spell && t.paidPower)) return false;
            }
            for (const auto id : world.pending)
                if (!DynamicActor(id) || !actors.insert(id).second) return false;
            return true;
        }

        bool Decode(const RawSaveRecord& record, TotemWorldSave& world)
        {
            if (record.version != kTotemSaveVersion || record.bytes.size() < sizeof(std::uint32_t)) return false;
            const std::span<const std::uint8_t> all = record.bytes;
            Reader payload{ all.first(all.size() - sizeof(std::uint32_t)) };
            Reader trailer{ all.last(sizeof(std::uint32_t)) };
            std::uint32_t crc{};
            return trailer.Field(crc) && crc == SaveRecordCrc32(payload.bytes) &&
                Fields(payload, world) && payload.bytes.empty() && Valid(world);
        }

        bool Resolve(const TotemWorldSave& raw, const TotemFormResolver& resolve, TotemWorldSave& mapped)
        {
            if (!resolve && (raw.state.count || !raw.pending.empty())) return false;
            const auto remap = [&](std::uint32_t id) -> std::uint32_t {
                std::uint32_t result{};
                return id && resolve(id, result) ? result : 0;
            };
            mapped.selection = raw.selection;
            mapped.state.recentSeconds = raw.state.recentSeconds;
            for (std::size_t i = 0; i < raw.state.count; ++i) {
                auto t = raw.state.entries[i];
                const auto ref = remap(raw.refs[i]);
                // Never delete or adopt the original raw handle after remapping failed.
                if (t.Alive() && !ref) continue;
                const auto cell = remap(raw.cells[i]);
                const bool hasSource = t.source != 0;
                t.owner = remap(t.owner);
                t.source = remap(t.source);
                if (t.owner != kPlayer || !cell || (hasSource && !t.source)) {
                    if (ref) mapped.pending.push_back(ref);
                    continue;
                }
                const auto dst = mapped.state.count++;
                mapped.state.entries[dst] = t;
                mapped.refs[dst] = ref;
                mapped.cells[dst] = cell;
            }
            for (const auto id : raw.pending)
                if (const auto ref = remap(id)) mapped.pending.push_back(ref);
            // Distinct old actors may have resolved to the same form. Reject even an active/pending collision.
            return Valid(mapped);
        }
    }

    TotemLoadPlan PlanTotemLoad(const TotemWorldSave& saved,
        const std::array<TotemReference, kMaxTotems>& refs, double elapsed) noexcept
    {
        TotemLoadPlan out{};
        if (saved.state.count > kMaxTotems) return out;
        const bool retry = elapsed >= 0.0 && elapsed < 1.0;
        out.candidates.recentSeconds = saved.state.recentSeconds;
        // Filter dead/missing actors BEFORE the oldest-over-limit rule. An invalid
        // newer actor must not evict an older one which can still be rebound.
        for (unsigned i = 0; i < saved.state.count; ++i) {
            const auto& e = saved.state.entries[i];
            if (refs[i] == TotemReference::Invalid) continue;
            if (refs[i] == TotemReference::Loading && e.Alive()) {
                if (!retry) continue;
                out.claims.restoring = true;
            }
            const auto j = out.candidates.count++;
            out.candidates.entries[j] = e;
            out.original[j] = i;
            out.claims.slots[out.claims.count++] = {e.id, e.kind, e.Alive(), false, false};
        }
        if (!out.claims.restoring) out.claims = {};
        return out;
    }

    std::optional<RawSaveRecord> WriteTotemRecord(const TotemWorldSave& world)
    {
        if (!Valid(world)) return std::nullopt;
        auto snapshot = world;
        Writer writer;
        if (!Fields(writer, snapshot)) return std::nullopt;
        writer.Field(SaveRecordCrc32(writer.bytes));
        return RawSaveRecord{ kRecordTotems, kTotemSaveVersion, std::move(writer.bytes) };
    }

    bool ReadTotemRecord(const SaveRecordBatch& batch, bool compatible, const TotemFormResolver& resolve,
        TotemWorldSave& out)
    {
        out = {};
        const RawSaveRecord* found = nullptr;
        for (const auto& record : batch.records) {
            if (record.type != kRecordTotems) continue;
            if (!compatible || found || !batch.complete) return false;
            found = &record;
        }
        if (!found) return true;
        TotemWorldSave raw, mapped;
        if (!Decode(*found, raw) || !Resolve(raw, resolve, mapped)) return false;
        out = std::move(mapped);
        return true;
    }
}
