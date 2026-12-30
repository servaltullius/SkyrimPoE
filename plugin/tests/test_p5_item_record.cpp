#include "core/Gen1ItemRecord.h"
#include "core/ItemDisplayName.h"
#include "core/SaveRecordFormat.h"
#include "test_harness.h"

#include <algorithm>
#include <array>
#include <limits>
#include <utility>

using namespace SkyrimPoE::Core;

namespace
{
    Gen1ItemRecord MakeItem(Gen1ItemClass itemClass = Gen1ItemClass::Equipment,
        Gen1Rarity rarity = Gen1Rarity::Normal)
    {
        Gen1ItemRecord item;
        item.baseId = itemClass == Gen1ItemClass::Equipment ? "base.Rawhide_Belt" : "base.Ruby";
        item.itemClass = itemClass;
        item.rarity = rarity;
        item.itemLevel = 72;
        return item;
    }

    void AddAffixes(Gen1ItemRecord& item, Gen1AffixType type, std::size_t count)
    {
        for (std::size_t index = 0; index < count; ++index) {
            item.affixes.push_back({ "affix.Test" + std::to_string(item.affixes.size() + 1), type, { 2.5 } });
        }
    }

    void PutU32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value)
    {
        for (unsigned shift = 0; shift < 32; shift += 8) {
            bytes.at(offset++) = static_cast<std::uint8_t>(value >> shift);
        }
    }

    template <class Record, class Read>
    void RejectTruncationAndTrailingBytes(const std::vector<std::uint8_t>& bytes, const Record& unchanged, Read read)
    {
        auto decoded = unchanged;
        for (std::size_t size = 0; size < bytes.size(); ++size) {
            POE_CHECK(!read(std::span(bytes).first(size), decoded));
            POE_CHECK(decoded == unchanged);
        }
        auto trailing = bytes;
        trailing.push_back(0);
        POE_CHECK(!read(trailing, decoded));
        POE_CHECK(decoded == unchanged);
    }

    template <class Record, class Write>
    void RejectWrite(const Record& record, Write write)
    {
        const std::vector<std::uint8_t> unchanged{ 0xAB };
        auto bytes = unchanged;
        POE_CHECK(!write(record, bytes));
        POE_CHECK(bytes == unchanged);
    }
}

POE_TEST("P5 ITEM v4 item codec uses the documented little-endian widths")
{
    auto item = MakeItem(Gen1ItemClass::Equipment, Gen1Rarity::Magic);
    item.baseId = "base.A";
    item.itemLevel = 45;
    item.implicitValues = { -2.5 };
    item.affixes = { { "affix.B", Gen1AffixType::Suffix, { 1.0 } } };
    item.charmSlots = 3;
    const std::vector<std::uint8_t> expected{
        6, 0, 0, 0, 'b', 'a', 's', 'e', '.', 'A',
        0, 1, 45, 0, 0, 0,                       // class, rarity, item level
        0, 0, 0, 0,                              // no unique ID
        1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 0xC0,  // implicit -2.5
        1, 0, 0, 0,                              // one affix
        7, 0, 0, 0, 'a', 'f', 'f', 'i', 'x', '.', 'B',
        1,                                       // suffix
        1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xF0, 0x3F, // affix value 1
        3, 0, 0, 0, 0                            // charm slots, no rare name
    };
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1ItemRecord(item, bytes));
    POE_CHECK(bytes == expected);
    Gen1ItemRecord decoded;
    POE_CHECK(ReadGen1ItemRecord(expected, decoded));
    POE_CHECK(decoded == item);
    RejectTruncationAndTrailingBytes(expected, MakeItem(), ReadGen1ItemRecord);
}

POE_TEST("P5 item codec enforces content IDs and list boundaries on writing and reading")
{
    auto item = MakeItem(Gen1ItemClass::Equipment, Gen1Rarity::Unique);
    item.baseId = "base." + std::string(kMaxGen1ContentIdBytes - 5, 'A');
    item.uniqueId = "unique.V3";
    item.implicitValues.resize(kMaxGen1ImplicitValues, 1.25);
    AddAffixes(item, Gen1AffixType::Prefix, kMaxGen1Affixes);
    item.affixes[0].values.resize(kMaxGen1AffixValues, -0.75);
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1ItemRecord(item, bytes));
    Gen1ItemRecord decoded;
    POE_CHECK(ReadGen1ItemRecord(bytes, decoded));
    POE_CHECK(decoded == item);

    const auto implicitCountOffset = 4 + item.baseId.size() + 1 + 1 + 4 + 4 + item.uniqueId.size();
    const auto affixCountOffset = implicitCountOffset + 4 + sizeof(double) * item.implicitValues.size();
    const auto affixValueCountOffset = affixCountOffset + 4 + 4 + item.affixes[0].affixId.size() + 1;
    const std::array<std::pair<std::size_t, std::uint32_t>, 4> badCounts{ {
        { 0, static_cast<std::uint32_t>(kMaxGen1ContentIdBytes + 1) },
        { implicitCountOffset, static_cast<std::uint32_t>(kMaxGen1ImplicitValues + 1) },
        { affixCountOffset, static_cast<std::uint32_t>(kMaxGen1Affixes + 1) },
        { affixValueCountOffset, static_cast<std::uint32_t>(kMaxGen1AffixValues + 1) },
    } };
    for (const auto& [offset, count] : badCounts) {
        auto damaged = bytes;
        PutU32(damaged, offset, count);
        POE_CHECK(!ReadGen1ItemRecord(damaged, decoded));
        POE_CHECK(decoded == item);
    }
    for (const auto offset : { std::size_t{ 4 }, 4 + item.baseId.size(), 5 + item.baseId.size(),
             affixValueCountOffset - 1, bytes.size() - 1 }) {
        auto damaged = bytes;
        damaged.at(offset) = 0xFF;
        POE_CHECK(!ReadGen1ItemRecord(damaged, decoded));
        POE_CHECK(decoded == item);
    }

    auto over = item;
    over.baseId += 'X';
    RejectWrite(over, WriteGen1ItemRecord);
    over = item;
    over.implicitValues.push_back(0.0);
    RejectWrite(over, WriteGen1ItemRecord);
    over = item;
    AddAffixes(over, Gen1AffixType::Prefix, 1);
    RejectWrite(over, WriteGen1ItemRecord);
    over = item;
    over.affixes[0].values.push_back(0.0);
    RejectWrite(over, WriteGen1ItemRecord);
    over = item;
    over.affixes[0].values[0] = std::numeric_limits<double>::infinity();
    RejectWrite(over, WriteGen1ItemRecord);
    over = item;
    over.uniqueId = "base.NotUnique";
    RejectWrite(over, WriteGen1ItemRecord);
    over = item;
    over.affixes[0].affixId = "affix.Bad-ID";
    RejectWrite(over, WriteGen1ItemRecord);
}

POE_TEST("P5 item codec enforces rarity-specific caps and keeps empty magic and rare items")
{
    for (const auto itemClass : { Gen1ItemClass::Equipment, Gen1ItemClass::Jewel }) {
        for (const auto rarity : { Gen1Rarity::Normal, Gen1Rarity::Magic, Gen1Rarity::Rare }) {
            auto item = MakeItem(itemClass, rarity);
            std::vector<std::uint8_t> bytes;
            Gen1ItemRecord decoded;
            POE_CHECK(WriteGen1ItemRecord(item, bytes));
            POE_CHECK(ReadGen1ItemRecord(bytes, decoded));
            POE_CHECK(decoded == item);

            const auto limit = rarity == Gen1Rarity::Normal ? 0u :
                rarity == Gen1Rarity::Magic ? 1u : itemClass == Gen1ItemClass::Jewel ? 2u : 3u;
            AddAffixes(item, Gen1AffixType::Prefix, limit);
            AddAffixes(item, Gen1AffixType::Suffix, limit);
            POE_CHECK(WriteGen1ItemRecord(item, bytes));
            POE_CHECK(ReadGen1ItemRecord(bytes, decoded));
            POE_CHECK(decoded == item);
            for (const auto type : { Gen1AffixType::Prefix, Gen1AffixType::Suffix }) {
                auto over = item;
                AddAffixes(over, type, 1);
                RejectWrite(over, WriteGen1ItemRecord);

                over.rarity = Gen1Rarity::Unique;
                over.uniqueId = "unique.Rawhide";
                POE_CHECK(WriteGen1ItemRecord(over, bytes));
                bytes.at(5 + over.baseId.size()) = static_cast<std::uint8_t>(rarity);
                const auto uniqueLengthOffset = 10 + over.baseId.size();
                PutU32(bytes, uniqueLengthOffset, 0);
                const auto uniqueBegin = bytes.begin() + static_cast<std::ptrdiff_t>(uniqueLengthOffset + 4);
                bytes.erase(uniqueBegin, uniqueBegin + static_cast<std::ptrdiff_t>(over.uniqueId.size()));
                POE_CHECK(!ReadGen1ItemRecord(bytes, decoded));
                POE_CHECK(decoded == item);
            }
        }
    }
}

POE_TEST("P5 item validation requires rarity-consistent unique IDs and rejects zero levels and duplicate affixes")
{
    POE_CHECK(IsGen1ItemContentId("affix.Good_Name.12"));
    POE_CHECK(!IsGen1ItemContentId("affix..BadName"));
    POE_CHECK(!IsGen1ItemContentId("affix.BadName."));
    auto item = MakeItem(Gen1ItemClass::Jewel, Gen1Rarity::Rare);
    auto invalid = item;
    invalid.itemLevel = 0;
    RejectWrite(invalid, WriteGen1ItemRecord);
    invalid = item;
    invalid.rarity = Gen1Rarity::Unique;
    RejectWrite(invalid, WriteGen1ItemRecord);
    invalid = item;
    invalid.uniqueId = "unique.Jewel";
    RejectWrite(invalid, WriteGen1ItemRecord);
    invalid = item;
    invalid.charmSlots = 1;
    RejectWrite(invalid, WriteGen1ItemRecord);

    AddAffixes(item, Gen1AffixType::Prefix, 1);
    AddAffixes(item, Gen1AffixType::Suffix, 1);
    invalid = item;
    invalid.affixes[1].affixId = invalid.affixes[0].affixId;
    RejectWrite(invalid, WriteGen1ItemRecord);
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1ItemRecord(item, bytes));
    const auto& id = item.affixes[1].affixId;
    const auto found = std::ranges::search(bytes, id);
    POE_CHECK(!found.empty());
    *(found.end() - 1) = '1';
    Gen1ItemRecord decoded;
    POE_CHECK(!ReadGen1ItemRecord(bytes, decoded));
}

POE_TEST("P5 ITEM v4 body preserves item keys, base forms, flags and the 8192-entry boundary")
{
    Gen1ItemsRecord items;
    const Gen1ItemsRecord::BaseForm form{ "A.esl", 0x00ABCDEF };
    items.items.push_back({ { 0x12345678, 0x1234 }, true, form, MakeItem() });
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1ItemsRecord(items, bytes));
    const std::array<std::uint8_t, 25> header{
        0, 1, 0, 0, 0, 0x78, 0x56, 0x34, 0x12, 0x34, 0x12, 1,
        5, 0, 0, 0, 'A', '.', 'e', 's', 'l', 0xEF, 0xCD, 0xAB, 0
    };
    POE_CHECK(std::ranges::equal(std::span(bytes).first(header.size()), header));
    Gen1ItemsRecord decoded;
    POE_CHECK(ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded == items);
    RejectTruncationAndTrailingBytes(bytes, Gen1ItemsRecord{},
        [](auto data, auto& out) { return ReadGen1ItemsRecord(data, out); });
    for (const auto& [offset, byte] : { std::pair{ 0u, 1u }, std::pair{ 0u, 2u }, std::pair{ 11u, 2u } }) {
        auto damaged = bytes;
        damaged.at(offset) = static_cast<std::uint8_t>(byte);
        POE_CHECK(!ReadGen1ItemsRecord(damaged, decoded));
        POE_CHECK(decoded == items);
    }
    auto given = items;
    given.starterCurrencyGiven = true;
    RejectWrite(given, WriteGen1ItemsRecord);

    for (std::uint32_t index = 1; index < SaveRecord::kMaxItemRecords; ++index) {
        items.items.push_back({ { 0x14, static_cast<std::uint16_t>(index) }, false, form, MakeItem() });
    }
    POE_CHECK(WriteGen1ItemsRecord(items, bytes));
    POE_CHECK(ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded == items);
    PutU32(bytes, 1, SaveRecord::kMaxItemRecords + 1);
    POE_CHECK(!ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded == items);
    items.items.push_back({ { 0x14, 0xFFFF }, false, form, MakeItem() });
    RejectWrite(items, WriteGen1ItemsRecord);
}

POE_TEST("P5 ITEM v4 base forms require a bounded plugin filename and a local FormID")
{
    Gen1ItemsRecord items;
    auto& entry = items.items.emplace_back(Gen1ItemsRecord::Entry{ { 0x14, 7 }, false,
        { std::string(kMaxGen1PluginNameBytes - 4, 'A') + ".esp", 0x00000800 }, MakeItem() });
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1ItemsRecord(items, bytes));
    Gen1ItemsRecord decoded;
    POE_CHECK(ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded == items);

    constexpr std::size_t pluginLengthOffset = 12;
    auto damaged = bytes;
    PutU32(damaged, pluginLengthOffset, kMaxGen1PluginNameBytes + 1);
    POE_CHECK(!ReadGen1ItemsRecord(damaged, decoded));
    POE_CHECK(decoded == items);
    damaged = bytes;
    damaged[pluginLengthOffset + sizeof(std::uint32_t)] = '\0';
    POE_CHECK(!ReadGen1ItemsRecord(damaged, decoded));
    POE_CHECK(decoded == items);
    damaged = bytes;
    PutU32(damaged, pluginLengthOffset + sizeof(std::uint32_t) + entry.baseForm.pluginName.size(), 0);
    POE_CHECK(!ReadGen1ItemsRecord(damaged, decoded));
    POE_CHECK(decoded == items);

    entry.baseForm.pluginName += 'X';
    RejectWrite(items, WriteGen1ItemsRecord);
    entry.baseForm.pluginName = "Data/Example.esp";
    RejectWrite(items, WriteGen1ItemsRecord);
    entry.baseForm.pluginName.clear();
    RejectWrite(items, WriteGen1ItemsRecord);
    entry.baseForm.pluginName = "Example.esp";
    entry.baseForm.localFormId = 0x03000800;
    RejectWrite(items, WriteGen1ItemsRecord);
}

POE_TEST("P5 ITEM v4 rejects repeated owner and UID keys across world and inventory entries")
{
    const Gen1ItemsRecord::BaseForm form{ "Example.esp", 0x800 };
    Gen1ItemsRecord items;
    items.items.push_back({ { 0x14, 0xC001 }, false, form, MakeItem() });
    std::vector<std::uint8_t> firstOnly;
    POE_CHECK(WriteGen1ItemsRecord(items, firstOnly));
    items.items.push_back({ { 0xFF001001, 0xC001 }, true, form, MakeItem() });
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1ItemsRecord(items, bytes));
    Gen1ItemsRecord decoded;
    POE_CHECK(ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded == items);

    PutU32(bytes, firstOnly.size(), items.items.front().key.ownerFormId);
    POE_CHECK(!ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded == items);
    items.items.back().key = items.items.front().key;
    POE_CHECK(!ValidateGen1ItemsRecord(items));
    RejectWrite(items, WriteGen1ItemsRecord);

    // 주인이 0인 항목은 주인을 잃은 기록이라 번호가 같아도 서로 다른 장비다.
    items.items.front().key.ownerFormId = 0;
    items.items.back().key.ownerFormId = 0;
    POE_CHECK(WriteGen1ItemsRecord(items, bytes));
    POE_CHECK(ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded == items);
}

POE_TEST("P5 retained ITEM v4 entries resave both names and change only the owner")
{
    auto item = MakeItem(Gen1ItemClass::Equipment, Gen1Rarity::Rare);
    item.baseId = "base.RetiredBody";
    item.implicitValues = { 1.5 };
    item.affixes.push_back({ "affix.RetiredStat", Gen1AffixType::Suffix, { 7.25 } });
    item.rareName = "악몽의 중심부";
    const Gen1ItemsRecord::Entry source{
        { 0x03124567, 0xC002 }, true, { "Missing Equipment.esp", 0x812 }, item, "악몽의 중심부 장비"
    };
    Gen1ItemsRecord retained{ false, { source } };
    std::vector<std::uint8_t> original;
    POE_CHECK(WriteGen1ItemsRecord(retained, original));
    POE_CHECK(ReadGen1ItemsRecord(original, retained));
    auto& key = retained.items.front().key;

    // 찾은 주인은 지금 로드 순서의 번호로, 찾지 못한 주인은 0으로 적는다. 옛 번호는 다시 저장하면 다른 플러그인을 가리킨다.
    for (const std::uint32_t newOwner : { 0x05124567u, 0u }) {
        key = Gen1ItemKeyForResave(key, newOwner);
        std::vector<std::uint8_t> saved;
        POE_CHECK(WriteGen1ItemsRecord(retained, saved));
        PutU32(original, sizeof(std::uint8_t) + sizeof(std::uint32_t), newOwner);
        POE_CHECK(saved == original);
    }
}

POE_TEST("P5 base forms survive load-order changes for full and light plugins")
{
    const auto full = CaptureGen1BaseForm(0x02AB1234, "Equipment.esp", 0x02, false);
    POE_CHECK(full && full->pluginName == "Equipment.esp" && full->localFormId == 0x00AB1234);
    POE_CHECK(ResolveGen1BaseFormId(*full, 0x09, false) == 0x09AB1234);
    POE_CHECK(ResolveGen1BaseFormId(*full, 0xFE, false) == 0);
    POE_CHECK(ResolveGen1BaseFormId(*full, 0xABC, true) == 0);
    POE_CHECK(!CaptureGen1BaseForm(0x02AB1234, "Other.esp", 0x01, false));

    const auto light = CaptureGen1BaseForm(0xFEABCDE1, "Equipment.esl", 0xABC, true);
    POE_CHECK(light && light->pluginName == "Equipment.esl" && light->localFormId == 0xDE1);
    POE_CHECK(ResolveGen1BaseFormId(*light, 0x123, true) == 0xFE123DE1);
    POE_CHECK(ResolveGen1BaseFormId(*light, 0x1000, true) == 0);
    POE_CHECK(!CaptureGen1BaseForm(0xFEABCDE1, "Other.esl", 0xABD, true));
    POE_CHECK(!CaptureGen1BaseForm(0xFEABC000, "Equipment.esl", 0xABC, true));
    POE_CHECK(!CaptureGen1BaseForm(0xFF001234, "Equipment.esp", 0xFF, false));
    POE_CHECK(!CaptureGen1BaseForm(0x00001234, "", 0, false));
    POE_CHECK(CaptureGen1BaseForm(0x00001234, "Skyrim.esm", 0, false).has_value());
}

POE_TEST("P5 GEAR v4 body preserves virtual keys, charm charges and socketed jewel names")
{
    Gen1GearRecord gear;
    gear.ring2 = { { 0x12345678, 0x1234 }, 0x90ABCDEF };
    gear.belt = { { 0x14, 7 }, 0x01ABCDEF };
    gear.charms = { { 2, "charm.Stone", 0.0 }, { 0, "charm.Ruby", 3.75 }, { 1, "charm.Sapphire", 40.0 } };
    gear.treeGeneration = 42;
    auto jewel = MakeItem(Gen1ItemClass::Jewel, Gen1Rarity::Rare);
    jewel.rareName = "진홍빛 가호";
    gear.jewels.push_back({ 12345, jewel });
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1GearRecord(gear, bytes));
    const std::array<std::uint8_t, 21> header{
        0x78, 0x56, 0x34, 0x12, 0x34, 0x12, 0xEF, 0xCD, 0xAB, 0x90,
        0x14, 0, 0, 0, 7, 0, 0xEF, 0xCD, 0xAB, 0x01,
        3
    };
    POE_CHECK(std::ranges::equal(std::span(bytes).first(header.size()), header));
    POE_CHECK(bytes.at(header.size()) == 2);
    RejectTruncationAndTrailingBytes(bytes, Gen1GearRecord{},
        [](auto data, auto& out) { return ReadGen1GearRecord(data, out); });
    Gen1GearRecord decoded;
    POE_CHECK(ReadGen1GearRecord(bytes, decoded));
    POE_CHECK(decoded == gear);
    auto returningJewels = decoded.jewels;
    POE_CHECK(ReturnGen1SocketedJewels(returningJewels, [](auto) { return true; }, [&](const auto& socket) {
        POE_CHECK(socket.item.rareName == jewel.rareName);
        return JewelDelivery::Tracked;
    }) == 1);
    // 플러그인이 빠져 주인이나 기본형을 찾지 못한 칸은 그 값만 0으로 저장된다(결정 569).
    using Slot = Gen1GearRecord::VirtualSlot;
    for (const auto& lost : { Slot{ { 0, 9 }, 0 }, Slot{ { 0x14, 9 }, 0 }, Slot{ { 0, 9 }, 0x01ABCDEF } }) {
        auto partial = gear;
        partial.ring2 = lost;
        partial.belt = lost;
        std::vector<std::uint8_t> saved;
        Gen1GearRecord loaded;
        POE_CHECK(WriteGen1GearRecord(partial, saved));
        POE_CHECK(ReadGen1GearRecord(saved, loaded));
        POE_CHECK(loaded == partial);
    }
    auto damaged = bytes;
    damaged.at(20) = 4;
    POE_CHECK(!ReadGen1GearRecord(damaged, decoded));
    POE_CHECK(decoded == gear);
    for (const auto slot : std::array<std::uint8_t, 2>{ 0, 3 }) {
        damaged = bytes;
        damaged.at(header.size()) = slot;
        POE_CHECK(!ReadGen1GearRecord(damaged, decoded));
        POE_CHECK(decoded == gear);
    }

    auto over = gear;
    over.charms.push_back({ 2, "charm.Topaz", 10.0 });
    RejectWrite(over, WriteGen1GearRecord);
    over = gear;
    over.jewels[0].item.itemClass = Gen1ItemClass::Equipment;
    RejectWrite(over, WriteGen1GearRecord);
    over = gear;
    over.charms[0].charmId = "charm.Bad-ID";
    RejectWrite(over, WriteGen1GearRecord);
    over = gear;
    over.charms[0].slotIndex = 0;
    RejectWrite(over, WriteGen1GearRecord);
    over.charms[0].slotIndex = 3;
    RejectWrite(over, WriteGen1GearRecord);
    over = gear;
    over.jewels.push_back(over.jewels.front());
    RejectWrite(over, WriteGen1GearRecord);

    for (std::uint32_t index = 1; index < SaveRecord::kMaxSocketedJewels; ++index) {
        gear.jewels.push_back({ index, jewel });
    }
    POE_CHECK(WriteGen1GearRecord(gear, bytes));
    POE_CHECK(ReadGen1GearRecord(bytes, decoded));
    POE_CHECK(decoded == gear);
    auto jewelCountOffset = header.size() + sizeof(std::uint32_t);
    for (const auto& charm : gear.charms) {
        jewelCountOffset += sizeof(std::uint8_t) + sizeof(std::uint32_t) + charm.charmId.size() + sizeof(double);
    }
    std::vector<std::uint8_t> jewelBytes;
    POE_CHECK(WriteGen1ItemRecord(jewel, jewelBytes));
    damaged = bytes;
    const auto secondNodeOffset = jewelCountOffset + 2 * sizeof(std::uint32_t) + jewelBytes.size();
    PutU32(damaged, secondNodeOffset, gear.jewels[0].nodeId);
    POE_CHECK(!ReadGen1GearRecord(damaged, decoded));
    POE_CHECK(decoded == gear);
    PutU32(bytes, jewelCountOffset, SaveRecord::kMaxSocketedJewels + 1);
    POE_CHECK(!ReadGen1GearRecord(bytes, decoded));
    POE_CHECK(decoded == gear);
    gear.jewels.push_back({ 65536, jewel });
    RejectWrite(gear, WriteGen1GearRecord);
}

POE_TEST("P5 ITEM v4 validates names and truncates only at a UTF-8 character boundary")
{
    auto item = MakeItem(Gen1ItemClass::Equipment, Gen1Rarity::Rare);
    POE_CHECK(ValidateGen1ItemRecord(item));
    const auto boundary = std::string(kMaxGen1NameBytes - std::string_view("빛").size(), 'A') + "빛";
    item.rareName = boundary;
    POE_CHECK(ValidateGen1ItemRecord(item));
    Gen1ItemsRecord items{ false, { { { 0x14, 1 }, false, { "Test.esp", 1 }, item, boundary } } };
    std::vector<std::uint8_t> bytes;
    POE_CHECK(WriteGen1ItemsRecord(items, bytes));
    Gen1ItemsRecord decoded;
    POE_CHECK(ReadGen1ItemsRecord(bytes, decoded) && decoded == items);
    const auto appliedNameOffset = bytes.size() - boundary.size() - sizeof(std::uint32_t);
    const auto rareNameOffset = appliedNameOffset - boundary.size() - sizeof(std::uint32_t);
    for (auto offset : { rareNameOffset, appliedNameOffset }) {
        for (std::uint8_t bad : { std::uint8_t{ 0 }, std::uint8_t{ 0x1F }, std::uint8_t{ 0x7F }, std::uint8_t{ 0xFF } }) {
            auto damaged = bytes;
            damaged.at(offset + sizeof(std::uint32_t)) = bad;
            POE_CHECK(!ReadGen1ItemsRecord(damaged, decoded) && decoded == items);
        }
        auto damaged = bytes;
        PutU32(damaged, offset, static_cast<std::uint32_t>(kMaxGen1NameBytes + 1));
        POE_CHECK(!ReadGen1ItemsRecord(damaged, decoded) && decoded == items);
    }

    auto overlong = items;
    const std::string prefix(kMaxGen1NameBytes - 1, 'a');
    overlong.items[0].item.rareName = prefix + "빛";
    overlong.items[0].appliedName = prefix + "빛";
    POE_CHECK(!ValidateGen1ItemsRecord(overlong));
    POE_CHECK(WriteGen1ItemsRecord(overlong, bytes));
    POE_CHECK(ReadGen1ItemsRecord(bytes, decoded));
    POE_CHECK(decoded.items[0].item.rareName == prefix && decoded.items[0].appliedName == prefix);

    item.rarity = Gen1Rarity::Magic;
    POE_CHECK(!ValidateGen1ItemRecord(item));
    RejectWrite(item, WriteGen1ItemRecord);
    item.rarity = Gen1Rarity::Rare;
    POE_CHECK(WriteGen1ItemRecord(item, bytes));
    bytes.at(sizeof(std::uint32_t) + item.baseId.size() + 1) = static_cast<std::uint8_t>(Gen1Rarity::Magic);
    POE_CHECK(!ReadGen1ItemRecord(bytes, item));
    for (char bad : { '\0', '\t', '\x7F', '\xFF' }) {
        item.rareName = std::string(1, bad);
        POE_CHECK(!ValidateGen1ItemRecord(item));
        RejectWrite(item, WriteGen1ItemRecord);
    }
}
