#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    enum class Gen1ItemClass : std::uint8_t { Equipment, Jewel };
    enum class Gen1Rarity : std::uint8_t { Normal, Magic, Rare, Unique };
    enum class Gen1AffixType : std::uint8_t { Prefix, Suffix };

    inline constexpr std::size_t kMaxGen1Affixes = 16;
    inline constexpr std::size_t kMaxGen1AffixValues = 32;
    inline constexpr std::size_t kMaxGen1ImplicitValues = 16;
    inline constexpr std::size_t kMaxGen1CharmSlots = 3;
    inline constexpr std::size_t kMaxGen1ContentIdBytes = 64;
    // Leave room for a full Windows filename in its UTF-8 encoding.
    inline constexpr std::size_t kMaxGen1PluginNameBytes = 255 * 4;

    [[nodiscard]] constexpr std::size_t Gen1AffixSlotsPerType(Gen1ItemClass itemClass, Gen1Rarity rarity) noexcept
    {
        switch (rarity) {
        case Gen1Rarity::Normal: return 0;
        case Gen1Rarity::Magic: return 1;
        case Gen1Rarity::Rare: return itemClass == Gen1ItemClass::Jewel ? 2 : 3;
        case Gen1Rarity::Unique: return kMaxGen1Affixes;
        }
        return 0;
    }

    struct Gen1RolledAffix
    {
        std::string affixId;
        Gen1AffixType type = Gen1AffixType::Prefix;
        std::vector<double> values;

        bool operator==(const Gen1RolledAffix&) const = default;
    };

    struct Gen1ItemRecord
    {
        std::string baseId;
        Gen1ItemClass itemClass = Gen1ItemClass::Equipment;
        Gen1Rarity rarity = Gen1Rarity::Normal;
        std::uint32_t itemLevel = 1;
        std::string uniqueId;
        std::vector<double> implicitValues;
        std::vector<Gen1RolledAffix> affixes;
        std::uint8_t charmSlots = 0;
        std::string rareName{};

        bool operator==(const Gen1ItemRecord&) const = default;
    };

    struct Gen1InventoryItemKey
    {
        std::uint32_t ownerFormId = 0;
        std::uint16_t uniqueId = 0;

        bool operator==(const Gen1InventoryItemKey&) const = default;
    };

    // 적용하지 못한 기록을 다시 저장할 때의 키. 주인을 찾지 못했으면(0) 0으로 적는다.
    // 옛 로드 순서의 번호를 남기면 지금 순서의 번호로 읽혀 다른 장비의 키와 겹치거나 다른 플러그인의 물건에 붙는다.
    [[nodiscard]] constexpr Gen1InventoryItemKey Gen1ItemKeyForResave(
        Gen1InventoryItemKey source, std::uint32_t mappedOwner) noexcept
    {
        return { mappedOwner, source.uniqueId };
    }

    struct Gen1ItemsRecord
    {
        struct BaseForm
        {
            std::string pluginName;
            std::uint32_t localFormId = 0;

            bool operator==(const BaseForm&) const = default;
        };

        struct Entry
        {
            Gen1InventoryItemKey key;
            bool isWorld = false;
            BaseForm baseForm;
            Gen1ItemRecord item;
            std::string appliedName{};

            bool operator==(const Entry&) const = default;
        };

        bool starterCurrencyGiven = false;
        std::vector<Entry> items;

        bool operator==(const Gen1ItemsRecord&) const = default;
    };

    // P6b 1단계는 채택된 웨이스톤 어픽스가 없다. 같은 티어의 실물 폼은 .ess에 있다.
    template <class IsWaystoneForm>
    std::size_t RemoveLegacyWaystoneTracking(Gen1ItemsRecord& record, IsWaystoneForm isWaystone)
    {
        return std::erase_if(record.items, [&](const auto& entry) { return isWaystone(entry.baseForm); });
    }

    struct Gen1GearRecord
    {
        struct VirtualSlot
        {
            Gen1InventoryItemKey key;
            std::uint32_t baseFormId = 0;

            bool operator==(const VirtualSlot&) const = default;
        };

        struct CharmSlot
        {
            std::uint8_t slotIndex = 0;
            std::string charmId;
            double charges = 0.0;

            bool operator==(const CharmSlot&) const = default;
        };

        struct SocketedJewel
        {
            std::uint32_t nodeId = 0;
            Gen1ItemRecord item;

            bool operator==(const SocketedJewel&) const = default;
        };

        VirtualSlot ring2;
        VirtualSlot belt;
        std::vector<CharmSlot> charms;
        std::uint32_t treeGeneration = 0;
        std::vector<SocketedJewel> jewels;

        bool operator==(const Gen1GearRecord&) const = default;
    };

    enum class JewelDelivery { Unchanged, Tracked, Untracked };
    constexpr JewelDelivery FailedJewelDelivery(std::int32_t before, std::int32_t after) noexcept
    {
        return after > before ? JewelDelivery::Untracked : JewelDelivery::Unchanged;
    }

    enum class JewelRemoval { Removed, InBag, Uncertain };

    constexpr JewelRemoval CheckJewelRemoval(std::int32_t before, std::int32_t after,
        std::optional<std::int32_t> remainingKeyCount) noexcept
    {
        if (!remainingKeyCount && static_cast<std::int64_t>(before) - after == 1) return JewelRemoval::Removed;
        return remainingKeyCount == 1 ? JewelRemoval::InBag : JewelRemoval::Uncertain;
    }

    enum class JewelIdentification { Identified, NoWisdom, NoJewel, Failed, RefundIncomplete };

    // Both debits report actual inventory deltas. A plain output already replaces the input jewel.
    template<class Wisdom, class Plain, class Deliver>
    JewelIdentification IdentifyJewelWithCosts(int wisdom, int plain, Wisdom changeWisdom, Plain changePlain, Deliver deliver)
    {
        if (plain <= 0) return JewelIdentification::NoJewel;
        if (wisdom <= 0) return JewelIdentification::NoWisdom;
        if (changeWisdom(-1) != -1) return JewelIdentification::RefundIncomplete;

        bool jewelRestored = false;
        switch (changePlain(-1)) {
        case -1: {
            const auto output = deliver();
            if (output == JewelDelivery::Tracked) return JewelIdentification::Identified;
            jewelRestored = output == JewelDelivery::Untracked || changePlain(1) == 1;
            break;
        }
        case 0:
            jewelRestored = true;
            break;
        }
        // Only the verified one-scroll debit is refundable when the jewel delta is unexpected.
        const bool scrollRestored = changeWisdom(1) == 1;
        return jewelRestored && scrollRestored ? JewelIdentification::Failed : JewelIdentification::RefundIncomplete;
    }

    template<class GivePlain>
    bool ReturnIncompatibleJewelForUninstall(bool formAvailable, GivePlain giveAndMeasure,
        std::size_t& plainJewels, std::size_t& lostJewels)
    {
        if (!formAvailable) {
            ++lostJewels;
            return true;
        }
        if (giveAndMeasure() <= 0) return false;
        ++plainJewels;
        return true;
    }

    template <class ShouldReturn, class GiveItem>
    std::size_t ReturnGen1SocketedJewels(std::vector<Gen1GearRecord::SocketedJewel>& sockets,
        ShouldReturn shouldReturn, GiveItem giveItem)
    {
        return std::erase_if(sockets, [&](const auto& socket) {
            return shouldReturn(socket.nodeId) && giveItem(socket) != JewelDelivery::Unchanged;
        });
    }

    [[nodiscard]] bool IsGen1ItemContentId(std::string_view id) noexcept;
    // Light plugins use their light index; full plugins use their regular load-order index.
    [[nodiscard]] std::optional<Gen1ItemsRecord::BaseForm> CaptureGen1BaseForm(std::uint32_t runtimeFormId,
        std::string_view pluginName, std::uint32_t pluginIndex, bool isLight);
    [[nodiscard]] std::uint32_t ResolveGen1BaseFormId(const Gen1ItemsRecord::BaseForm& form,
        std::uint32_t pluginIndex, bool isLight) noexcept;
    [[nodiscard]] bool ValidateGen1ItemRecord(const Gen1ItemRecord& item, std::string* error = nullptr);
    [[nodiscard]] bool ValidateGen1ItemsRecord(const Gen1ItemsRecord& items);
    [[nodiscard]] bool ValidateGen1GearRecord(const Gen1GearRecord& gear);

    // Each codec handles a whole body, with no SKSE record header. A failure leaves the destination intact.
    // Numeric fields are little-endian. Strings and lists have u32 lengths except GEAR's u8 charm count.
    [[nodiscard]] bool WriteGen1ItemRecord(const Gen1ItemRecord& item, std::vector<std::uint8_t>& out);
    [[nodiscard]] bool ReadGen1ItemRecord(std::span<const std::uint8_t> bytes, Gen1ItemRecord& out);
    [[nodiscard]] bool WriteGen1ItemsRecord(const Gen1ItemsRecord& items, std::vector<std::uint8_t>& out);
    [[nodiscard]] bool ReadGen1ItemsRecord(std::span<const std::uint8_t> bytes, Gen1ItemsRecord& out, bool hasNames = true);
    [[nodiscard]] bool WriteGen1GearRecord(const Gen1GearRecord& gear, std::vector<std::uint8_t>& out);
    [[nodiscard]] bool ReadGen1GearRecord(std::span<const std::uint8_t> bytes, Gen1GearRecord& out, bool hasNames = true);
}
