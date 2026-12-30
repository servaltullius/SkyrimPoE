#include "core/Gen1ItemRecord.h"
#include "core/SaveAffixList.h"
#include "core/SaveRecordFormat.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_set>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        static_assert(std::endian::native == std::endian::little);
        static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559);

        constexpr bool IsAsciiLetter(char ch) noexcept
        {
            return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        }

        bool MatchesId(std::string_view id, std::string_view prefix) noexcept
        {
            return id.starts_with(prefix) && IsGen1ItemContentId(id);
        }

        bool ValidValues(const std::vector<double>& values, std::size_t limit) noexcept
        {
            return values.size() <= limit && std::ranges::all_of(values, [](double value) {
                return std::isfinite(value);
            });
        }

        bool ValidBaseForm(const Gen1ItemsRecord::BaseForm& form) noexcept
        {
            constexpr std::string_view invalidFilenameChars = "<>:\"/\\|?*";
            return form.localFormId != 0 && form.localFormId <= 0x00FFFFFFu &&
                !form.pluginName.empty() && form.pluginName.size() <= kMaxGen1PluginNameBytes &&
                form.pluginName != "." && form.pluginName != ".." &&
                form.pluginName.find_first_of(invalidFilenameChars) == std::string::npos &&
                std::ranges::none_of(form.pluginName, [](unsigned char ch) { return ch < 0x20; });
        }

        struct Writer
        {
            std::vector<std::uint8_t> bytes;
            bool fits = true;

            void Append(const void* data, std::size_t size)
            {
                if (!fits || size > kMaxSaveRecordBytes - bytes.size()) {
                    fits = false;
                    return;
                }
                if (size != 0) {
                    const auto* first = static_cast<const std::uint8_t*>(data);
                    bytes.insert(bytes.end(), first, first + size);
                }
            }

            template <class T>
            void Pod(T value) { Append(&value, sizeof(T)); }

            void String(std::string_view value)
            {
                Pod(static_cast<std::uint32_t>(value.size()));
                Append(value.data(), value.size());
            }

            void Name(std::string_view value)
            {
                fits = WriteGen1SaveName([this](const void* data, std::size_t size) {
                    Append(data, size);
                    return fits;
                }, value);
            }

            void Values(const std::vector<double>& values)
            {
                Pod(static_cast<std::uint32_t>(values.size()));
                Append(values.data(), values.size() * sizeof(double));
            }

            void Key(const Gen1InventoryItemKey& key)
            {
                Pod(key.ownerFormId);
                Pod(key.uniqueId);
            }

            void VirtualSlot(const Gen1GearRecord::VirtualSlot& slot)
            {
                Key(slot.key);
                Pod(slot.baseFormId);
            }

            bool Finish(std::vector<std::uint8_t>& out)
            {
                if (!fits) return false;
                out = std::move(bytes);
                return true;
            }
        };

        struct Reader
        {
            std::span<const std::uint8_t> bytes;

            bool Copy(void* data, std::size_t size)
            {
                if (size > bytes.size()) return false;
                if (size != 0) {
                    std::memcpy(data, bytes.data(), size);
                    bytes = bytes.subspan(size);
                }
                return true;
            }

            template <class T>
            bool Pod(T& value) { return Copy(&value, sizeof(T)); }

            bool Flag(bool& value)
            {
                std::uint8_t byte = 0;
                if (!Pod(byte) || byte > 1) return false;
                value = byte != 0;
                return true;
            }

            bool String(std::string& value, std::size_t limit = kMaxGen1ContentIdBytes)
            {
                std::uint32_t size = 0;
                if (!Pod(size) || size > limit || size > bytes.size()) return false;
                value.resize(size);
                return Copy(value.data(), size);
            }

            bool Values(std::vector<double>& values, std::size_t limit)
            {
                std::uint32_t count = 0;
                if (!Pod(count) || count > limit || count > bytes.size() / sizeof(double)) return false;
                values.resize(count);
                return Copy(values.data(), count * sizeof(double));
            }

            bool Key(Gen1InventoryItemKey& key)
            {
                return Pod(key.ownerFormId) && Pod(key.uniqueId);
            }

            bool VirtualSlot(Gen1GearRecord::VirtualSlot& slot)
            {
                return Key(slot.key) && Pod(slot.baseFormId);
            }
        };

        void WriteItem(Writer& writer, const Gen1ItemRecord& item)
        {
            writer.String(item.baseId);
            writer.Pod(static_cast<std::uint8_t>(item.itemClass));
            writer.Pod(static_cast<std::uint8_t>(item.rarity));
            writer.Pod(item.itemLevel);
            writer.String(item.uniqueId);
            writer.Values(item.implicitValues);
            writer.Pod(static_cast<std::uint32_t>(item.affixes.size()));
            for (const auto& affix : item.affixes) {
                writer.String(affix.affixId);
                writer.Pod(static_cast<std::uint8_t>(affix.type));
                writer.Values(affix.values);
            }
            writer.Pod(item.charmSlots);
            writer.Name(item.rareName);
        }

        bool ReadItem(Reader& reader, Gen1ItemRecord& item, bool hasNames)
        {
            std::uint8_t itemClass = 0;
            std::uint8_t rarity = 0;
            std::uint32_t count = 0;
            if (!reader.String(item.baseId) || !reader.Pod(itemClass) || !reader.Pod(rarity) ||
                !reader.Pod(item.itemLevel) || !reader.String(item.uniqueId) ||
                !reader.Values(item.implicitValues, kMaxGen1ImplicitValues) ||
                !reader.Pod(count) || count > kMaxGen1Affixes) {
                return false;
            }
            item.itemClass = static_cast<Gen1ItemClass>(itemClass);
            item.rarity = static_cast<Gen1Rarity>(rarity);
            item.affixes.resize(count);
            for (auto& affix : item.affixes) {
                std::uint8_t type = 0;
                if (!reader.String(affix.affixId) || !reader.Pod(type) ||
                    !reader.Values(affix.values, kMaxGen1AffixValues)) {
                    return false;
                }
                affix.type = static_cast<Gen1AffixType>(type);
            }
            return reader.Pod(item.charmSlots) && (!hasNames || reader.String(item.rareName, kMaxGen1NameBytes));
        }
    }

    bool IsGen1ItemContentId(std::string_view id) noexcept
    {
        const auto dot = id.find('.');
        if (id.size() > kMaxGen1ContentIdBytes || dot == std::string_view::npos ||
            dot == 0 || dot + 1 == id.size() || id[dot + 1] == '.' || id.back() == '.') {
            return false;
        }
        return std::ranges::all_of(id.substr(0, dot), [](char ch) {
            return ch >= 'a' && ch <= 'z';
        }) && std::ranges::all_of(id.substr(dot + 1), [](char ch) {
            return IsAsciiLetter(ch) || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_';
        });
    }

    static bool ValidateItem(const Gen1ItemRecord& item, std::string* error, bool forWrite)
    {
        const auto reject = [error](const char* message) {
            if (error) *error = message;
            return false;
        };
        if (!MatchesId(item.baseId, "base.") ||
            (item.rarity == Gen1Rarity::Unique ? !MatchesId(item.uniqueId, "unique.") : !item.uniqueId.empty())) {
            return reject("Invalid base or unique content ID.");
        }
        if (item.itemClass > Gen1ItemClass::Jewel || item.rarity > Gen1Rarity::Unique) {
            return reject("Invalid item class or rarity.");
        }
        if ((!forWrite && !IsValidGen1SaveName(item.rareName)) ||
            (item.rarity != Gen1Rarity::Rare && !item.rareName.empty())) {
            return reject("Invalid rare name for the item.");
        }
        if (item.itemLevel == 0 || !ValidValues(item.implicitValues, kMaxGen1ImplicitValues) ||
            item.charmSlots > kMaxGen1CharmSlots || (item.itemClass == Gen1ItemClass::Jewel && item.charmSlots != 0)) {
            return reject("Invalid item level, implicit values or charm slots.");
        }
        if (item.affixes.size() > kMaxGen1Affixes) {
            return reject("Too many affixes.");
        }
        std::size_t prefixCount = 0;
        for (std::size_t index = 0; index < item.affixes.size(); ++index) {
            const auto& affix = item.affixes[index];
            if (!MatchesId(affix.affixId, "affix.") || affix.type > Gen1AffixType::Suffix ||
                !ValidValues(affix.values, kMaxGen1AffixValues)) {
                return reject("Invalid affix content ID, type or values.");
            }
            const auto previous = std::span(item.affixes).first(index);
            if (std::ranges::find(previous, affix.affixId, &Gen1RolledAffix::affixId) != previous.end()) {
                return reject("Duplicate affix content ID.");
            }
            if (affix.type == Gen1AffixType::Prefix) ++prefixCount;
        }
        const auto suffixCount = item.affixes.size() - prefixCount;
        const auto limit = Gen1AffixSlotsPerType(item.itemClass, item.rarity);
        if (prefixCount > limit || suffixCount > limit) {
            return reject("Affix slots exceeded for the item's class and rarity.");
        }
        if (error) error->clear();
        return true;
    }

    bool ValidateGen1ItemRecord(const Gen1ItemRecord& item, std::string* error)
    {
        return ValidateItem(item, error, false);
    }

    static bool ValidateItems(const Gen1ItemsRecord& items, bool forWrite)
    {
        if (items.starterCurrencyGiven || items.items.size() > SaveRecord::kMaxItemRecords) {
            return false;
        }
        std::unordered_set<std::uint64_t> keys;
        keys.reserve(items.items.size());
        return std::ranges::all_of(items.items, [&keys, forWrite](const auto& entry) {
            const auto key = (static_cast<std::uint64_t>(entry.key.ownerFormId) << 16u) | entry.key.uniqueId;
            // 주인을 잃은 기록(0)끼리는 원래 주인이 달라 번호가 같을 수 있다.
            return (entry.key.ownerFormId == 0 || keys.insert(key).second) &&
                ValidBaseForm(entry.baseForm) && ValidateItem(entry.item, nullptr, forWrite) &&
                (forWrite || IsValidGen1SaveName(entry.appliedName));
        });
    }

    bool ValidateGen1ItemsRecord(const Gen1ItemsRecord& items)
    {
        return ValidateItems(items, false);
    }

    std::optional<Gen1ItemsRecord::BaseForm> CaptureGen1BaseForm(std::uint32_t runtimeFormId,
        std::string_view pluginName, std::uint32_t pluginIndex, bool isLight)
    {
        if (runtimeFormId == 0 || pluginName.empty() || pluginName.size() > kMaxGen1PluginNameBytes) {
            return std::nullopt;
        }
        const std::uint32_t mask = isLight ? 0x00000FFFu : 0x00FFFFFFu;
        Gen1ItemsRecord::BaseForm form{ std::string(pluginName), runtimeFormId & mask };
        if (ResolveGen1BaseFormId(form, pluginIndex, isLight) != runtimeFormId) {
            return std::nullopt;
        }
        return form;
    }

    std::uint32_t ResolveGen1BaseFormId(const Gen1ItemsRecord::BaseForm& form,
        std::uint32_t pluginIndex, bool isLight) noexcept
    {
        if (!ValidBaseForm(form)) {
            return 0;
        }
        if (isLight) {
            if (pluginIndex > 0xFFFu || form.localFormId > 0xFFFu) {
                return 0;
            }
            return 0xFE000000u | (pluginIndex << 12u) | form.localFormId;
        }
        if (pluginIndex >= 0xFEu) {
            return 0;
        }
        return (pluginIndex << 24u) | form.localFormId;
    }

    static bool ValidateGear(const Gen1GearRecord& gear, bool forWrite)
    {
        if (gear.charms.size() > kMaxGen1CharmSlots || gear.jewels.size() > SaveRecord::kMaxSocketedJewels) {
            return false;
        }
        std::array<bool, kMaxGen1CharmSlots> occupied{};
        for (const auto& charm : gear.charms) {
            if (charm.slotIndex >= occupied.size() || occupied[charm.slotIndex] ||
                !MatchesId(charm.charmId, "charm.") || !std::isfinite(charm.charges) || charm.charges < 0.0) {
                return false;
            }
            occupied[charm.slotIndex] = true;
        }
        std::unordered_set<std::uint32_t> nodes;
        return std::ranges::all_of(gear.jewels, [&nodes, forWrite](const auto& jewel) {
            return jewel.item.itemClass == Gen1ItemClass::Jewel && nodes.insert(jewel.nodeId).second &&
                ValidateItem(jewel.item, nullptr, forWrite);
        });
    }

    bool ValidateGen1GearRecord(const Gen1GearRecord& gear)
    {
        return ValidateGear(gear, false);
    }

    bool WriteGen1ItemRecord(const Gen1ItemRecord& item, std::vector<std::uint8_t>& out)
    {
        if (!ValidateItem(item, nullptr, true)) return false;
        Writer writer;
        WriteItem(writer, item);
        return writer.Finish(out);
    }

    bool ReadGen1ItemRecord(std::span<const std::uint8_t> bytes, Gen1ItemRecord& out)
    {
        if (bytes.size() > kMaxSaveRecordBytes) return false;
        Reader reader{ bytes };
        Gen1ItemRecord item;
        if (!ReadItem(reader, item, true) || !reader.bytes.empty() || !ValidateGen1ItemRecord(item)) return false;
        out = std::move(item);
        return true;
    }

    bool WriteGen1ItemsRecord(const Gen1ItemsRecord& items, std::vector<std::uint8_t>& out)
    {
        if (!ValidateItems(items, true)) return false;
        Writer writer;
        writer.Pod(static_cast<std::uint8_t>(items.starterCurrencyGiven));
        writer.Pod(static_cast<std::uint32_t>(items.items.size()));
        for (const auto& entry : items.items) {
            writer.Key(entry.key);
            writer.Pod(static_cast<std::uint8_t>(entry.isWorld));
            writer.String(entry.baseForm.pluginName);
            writer.Pod(entry.baseForm.localFormId);
            WriteItem(writer, entry.item);
            writer.Name(entry.appliedName);
            if (!writer.fits) return false;
        }
        return writer.Finish(out);
    }

    bool ReadGen1ItemsRecord(std::span<const std::uint8_t> bytes, Gen1ItemsRecord& out, bool hasNames)
    {
        if (bytes.size() > kMaxSaveRecordBytes) return false;
        Reader reader{ bytes };
        Gen1ItemsRecord items;
        std::uint32_t count = 0;
        if (!reader.Flag(items.starterCurrencyGiven) || items.starterCurrencyGiven ||
            !reader.Pod(count) || count > SaveRecord::kMaxItemRecords) {
            return false;
        }
        items.items.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            auto& entry = items.items.emplace_back();
            if (!reader.Key(entry.key) || !reader.Flag(entry.isWorld) ||
                !reader.String(entry.baseForm.pluginName, kMaxGen1PluginNameBytes) ||
                !reader.Pod(entry.baseForm.localFormId) || !ReadItem(reader, entry.item, hasNames) ||
                (hasNames && !reader.String(entry.appliedName, kMaxGen1NameBytes))) {
                return false;
            }
        }
        if (!reader.bytes.empty() || !ValidateGen1ItemsRecord(items)) return false;
        out = std::move(items);
        return true;
    }

    bool WriteGen1GearRecord(const Gen1GearRecord& gear, std::vector<std::uint8_t>& out)
    {
        if (!ValidateGear(gear, true)) return false;
        Writer writer;
        writer.VirtualSlot(gear.ring2);
        writer.VirtualSlot(gear.belt);
        writer.Pod(static_cast<std::uint8_t>(gear.charms.size()));
        for (const auto& charm : gear.charms) {
            writer.Pod(charm.slotIndex);
            writer.String(charm.charmId);
            writer.Pod(charm.charges);
        }
        writer.Pod(gear.treeGeneration);
        writer.Pod(static_cast<std::uint32_t>(gear.jewels.size()));
        for (const auto& jewel : gear.jewels) {
            writer.Pod(jewel.nodeId);
            WriteItem(writer, jewel.item);
        }
        return writer.Finish(out);
    }

    bool ReadGen1GearRecord(std::span<const std::uint8_t> bytes, Gen1GearRecord& out, bool hasNames)
    {
        if (bytes.size() > kMaxSaveRecordBytes) return false;
        Reader reader{ bytes };
        Gen1GearRecord gear;
        std::uint8_t charmCount = 0;
        if (!reader.VirtualSlot(gear.ring2) || !reader.VirtualSlot(gear.belt) ||
            !reader.Pod(charmCount) || charmCount > kMaxGen1CharmSlots) {
            return false;
        }
        gear.charms.resize(charmCount);
        for (auto& charm : gear.charms) {
            if (!reader.Pod(charm.slotIndex) || !reader.String(charm.charmId) || !reader.Pod(charm.charges)) return false;
        }
        std::uint32_t jewelCount = 0;
        if (!reader.Pod(gear.treeGeneration) || !reader.Pod(jewelCount) || jewelCount > SaveRecord::kMaxSocketedJewels) {
            return false;
        }
        gear.jewels.resize(jewelCount);
        for (auto& jewel : gear.jewels) {
            if (!reader.Pod(jewel.nodeId) || !ReadItem(reader, jewel.item, hasNames)) return false;
        }
        if (!reader.bytes.empty() || !ValidateGen1GearRecord(gear)) return false;
        out = std::move(gear);
        return true;
    }
}
