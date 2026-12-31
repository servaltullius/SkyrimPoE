#include "test_harness.h"
#include "runtime/AutoTest.h"
#include "core/Config.h"
#include "core/Gen1ItemRecord.h"
#include "core/ItemTooltipLines.h"

#include <thread>

using namespace SkyrimPoE::Core;
using namespace SkyrimPoE::Core::Grid;

POE_TEST("Grid equipment fingerprints change when only the rare name changes")
{
    Gen1ItemRecord item{ .baseId = "base.Test", .rarity = Gen1Rarity::Rare };
    const auto original = EquipmentFingerprint(item);
    item.rareName = "별의 상처";
    const auto named = EquipmentFingerprint(item);
    POE_CHECK(original != named);
    item.rareName = "별의 가호";
    POE_CHECK(EquipmentFingerprint(item) != named);
    item.rareName.clear();
    POE_CHECK(EquipmentFingerprint(item) == original);
}

POE_TEST("Grid formatter preserves UTF-8, affixes, rarity and unmet requirements")
{
    ItemTooltip input;
    for (unsigned i = 0; i < 55; ++i) input.name += "가";
    input.tracked = true;
    input.requirementsMet = false;
    input.equipment = nlohmann::json{{"name", "검"}, {"rarity", "rare"}, {"itemLevel", 50},
        {"requirements", {{"level", 49}}}, {"implicit", nlohmann::json::array()}, {"affixes", nlohmann::json::array()}};
    for (int i = 0; i < 12; ++i) (*input.equipment)["affixes"].push_back({{"type", "prefix"}, {"textKo", "피해 증가"}});
    const auto exact = BuildItemTooltipLines(input);
    POE_CHECK(exact.size() == 16 && exact[2].rgba == 0xff5555ff);
    POE_CHECK(std::string(exact.back().text) == "접두 · 피해 증가");

    for (int i = 0; i < 3; ++i) (*input.equipment)["affixes"].push_back({{"type", "suffix"}, {"textKo", "화염 저항"}});
    const auto lines = BuildItemTooltipLines(input);
    POE_CHECK(lines.size() == 16);
    auto text = std::string(lines.front().text);
    POE_CHECK(text.size() <= 127 && text.ends_with("…"));
    POE_CHECK(!nlohmann::json(text).dump().empty()); // throws on broken UTF-8
    POE_CHECK(lines.front().rgba == ItemRarityColor("rare") && lines.front().separatorBefore == 0);
    POE_CHECK(std::string(lines[1].text) == "아이템 레벨 50");
    POE_CHECK(std::string(lines[2].text) == "요구치 · 레벨 49 (모자람)" && lines[2].rgba == 0xff5555ff);
    POE_CHECK(std::string(lines[3].text) == "채울 때까지 수치와 옵션이 꺼집니다" && lines[3].rgba == 0xff5555ff);
    POE_CHECK(std::string(lines[4].text) == "접두 · 피해 증가");
    POE_CHECK(std::string(lines[14].text) == "접두 · 피해 증가");
    POE_CHECK(std::string(lines.back().text) == "…외 4줄(장비 탭)");
}

POE_TEST("Grid formatter keeps fixed effects and uses the supplied gear key")
{
    ItemTooltip item;
    item.tracked = true;
    item.equipment = nlohmann::json{{"name", "검"}, {"rarity", "normal"}, {"itemLevel", 10},
        {"requirements", {{"level", 10}}},
        {"implicit", nlohmann::json::array({{{"textKo", "명중"}, {"rollable", false}}})},
        {"affixes", nlohmann::json::array()}};
    item.charmSlots = 2;
    const auto lines = BuildItemTooltipLines(item, "F6");
    POE_CHECK(std::string(lines[3].text) == "고정 · 명중 (효과 미적용)");
    POE_CHECK(std::string(lines[4].text) == "호신부 2칸");
    POE_CHECK(std::string(lines.back().text) == "자세한 것은 장비 탭(F6)");
    POE_CHECK(std::string(BuildItemTooltipLines(item).back().text) == "자세한 것은 장비 탭");
}

POE_TEST("Grid snapshot remains coherent during concurrent replacement")
{
    Snapshots views;
    std::atomic<bool> done{}, mismatch{};
    std::atomic<unsigned> reads{};
    auto publish = [&](unsigned revision) {
        auto view = std::make_unique<Snapshot>();
        view->revision = revision;
        Tile tile;
        tile.key = {20, 100, 17};
        tile.overlay.count = 1;
        tile.overlay.badges[0].iconId = revision;
        view->tiles.push_back(std::move(tile));
        views.Publish(std::move(view));
    };
    publish(1);
    std::thread reader([&] {
        do {
            views.Read([&](const Snapshot* v) {
                const auto* tile = v->Find({20,100,17});
                std::this_thread::yield();
                if (!tile || tile->overlay.badges[0].iconId != v->revision) mismatch = true;
                ++reads;
                return true;
            });
        } while (!done);
    });
    while (!reads.load()) std::this_thread::yield();
    for (unsigned i = 2; i < 1000; ++i) publish(i);
    done = true;
    reader.join();
    POE_CHECK(!mismatch && reads > 0);
}

POE_TEST("Grid drop role, badge, quantity, partner, duplicate and queue capacity")
{
    DropQueue queue;
    Snapshot view{1, 2, 20, kPartnerNone, true};
    Tile support;
    support.role = Role::Support;
    support.key = {20, 50, 0};
    support.safeToDrop = true;
    support.count = 4;
    Tile skill;
    skill.role = Role::Skill;
    skill.key = {20, 70, 1};
    skill.safeToDrop = true;
    skill.count = 1;
    skill.allowedSources = {support.key};
    skill.overlay.count = 2;
    skill.overlay.badges[0].state = kBadgeFilled;
    view.tiles = {support, skill};
    DropQuery q{skill.key, support.key, 4, 1, 0};
    Request out{};
    POE_CHECK(Offer(&view, q, queue) == kDropAccept && !queue.Pop(out));
    view.partnerKind = kPartnerMerchant;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    view.partnerKind = kPartnerPickpocket;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    view.partnerKind = kPartnerNone;
    q.badgeIndex = 0;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    q.badgeIndex = 1;
    q.draggedCount = 5;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    q.draggedCount = 1;
    q.commit = 1;
    POE_CHECK(Offer(&view, q, queue) == kDropAccept);
    q.commit = 0;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    q.commit = 1;
    view.tiles.back().key.uid = q.target.uid = 2;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    POE_CHECK(queue.Pop(out) && out.query.target.uid == 1);
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    q.commit = 0;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    ++view.revision;
    POE_CHECK(Offer(&view, q, queue) == kDropAccept);
    for (unsigned i = 0; i < DropQueue::capacity; ++i) {
        ++view.revision;
        q.target.uid = static_cast<std::uint16_t>(1 + i);
        POE_CHECK(queue.Push({q, view.revision, view.session}));
    }
    ++view.revision;
    POE_CHECK(!queue.Push({q, view.revision, view.session}));
    for (unsigned i = 0; i < DropQueue::capacity; ++i) POE_CHECK(queue.Pop(out) && out.query.target.uid == 1+i);
    POE_CHECK(!queue.Pop(out));
}

POE_TEST("Grid drop rejects partners and non-gear currency but checks the exact source row")
{
    DropQueue queue;
    Snapshot view{1, 2, 20, kPartnerMerchant, true};
    Tile source;
    source.role = CurrencyRole(Gen1CurrencyAction::Regal);
    source.key = {20, 50, 0};
    source.safeToDrop = true;
    source.count = 1;
    Tile gear;
    gear.role = Role::Gear;
    gear.key = {20, 70, 0};
    gear.safeToDrop = true;
    gear.count = 1;
    gear.allowedSources = {source.key};
    view.tiles = {source, gear};
    DropQuery q{gear.key, source.key, 1, -1, 0};
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    q.dragged.owner = view.tiles.front().key.owner = 40;
    std::ranges::sort(view.tiles, {}, [](const Tile& tile){ return Identity(tile.key); });
    POE_CHECK(Offer(&view, q, queue) == kDropReject);
    view.tiles = {source, gear};
    q.dragged = source.key;
    q.target.owner = view.tiles.back().key.owner = 40;
    POE_CHECK(Offer(&view, q, queue) == kDropReject);
    view.tiles = {source, gear};
    q.target = gear.key;
    view.partnerKind = kPartnerNone;
    POE_CHECK(Offer(&view, q, queue) == kDropAccept);
    q.dragged.uid = view.tiles.front().key.uid = 12;
    POE_CHECK(Offer(&view, q, queue) == kDropBlocked);
    q.dragged.uid = view.tiles.front().key.uid = 0;
    view.tiles.front().role = CurrencyRole(Gen1CurrencyAction::Jeweller);
    POE_CHECK(Offer(&view, q, queue) == kDropReject);
    view.tiles.front().role = CurrencyRole(Gen1CurrencyAction::Regret);
    POE_CHECK(Offer(&view, q, queue) == kDropReject);
}

POE_TEST("Grid queued requests retain the source and target instances and equipment rolls")
{
    Gen1ItemRecord gear;
    gear.baseId = "base.example";
    gear.itemLevel = 5;
    gear.rarity = Gen1Rarity::Magic;
    gear.affixes.push_back({"affix.example", Gen1AffixType::Prefix, {1.0}});
    const auto fingerprint = EquipmentFingerprint(gear);
    const auto same = gear;
    POE_CHECK(fingerprint != 0 && fingerprint == EquipmentFingerprint(same));
    gear.affixes.front().values[0] = 2.0;
    POE_CHECK(fingerprint != EquipmentFingerprint(gear));

    Tile source;
    source.key = {20, 50, 4};
    source.instance = 75;
    source.count = 1;
    Tile target;
    target.key = {20, 70, 7};
    target.instance = fingerprint;
    target.count = 1;
    source.role = Role::Currency;
    target.role = Role::Gear;
    source.safeToDrop = target.safeToDrop = true;
    target.allowedSources = {source.key};
    Snapshot view{1, 2, 20, kPartnerNone, true, {source, target}};
    DropQueue queue;
    const DropQuery query{target.key, source.key, 1, -1, 1};
    Request request;
    POE_CHECK(Offer(&view, query, queue) == kDropAccept && queue.Pop(request));
    POE_CHECK(request.Matches(source, target));
    ++source.instance;
    POE_CHECK(!request.Matches(source, target));
    --source.instance;
    target.instance = EquipmentFingerprint(gear);
    POE_CHECK(!request.Matches(source, target));
    target.instance = fingerprint;
    ++target.count;
    POE_CHECK(!request.Matches(source, target));
}

POE_TEST("Grid dual rings retain both worn instances including equal bases")
{
    RingSlots<int> rings;
    rings.Add({true, 90, 2}, 1);
    rings.Add({true, 90, 2}, 2);
    POE_CHECK(rings.worn[0]->unit == 1 && !rings.worn[1]);
    rings.Add({false, 100, 5}, 2);
    POE_CHECK(rings.worn[0]->unit == 1 && rings.worn[1]->unit == 2);
    RingSlots<int> sameBase;
    sameBase.Add({false, 90, 23}, 1);
    sameBase.Add({false, 90, 4}, 2);
    POE_CHECK(sameBase.worn[0]->key.uid == 4 && sameBase.worn[1]->key.uid == 23);
    RingSlots<int> leftOnly;
    leftOnly.Add({false, 90, 4}, 2);
    POE_CHECK(!leftOnly.worn[0] && leftOnly.worn[1]->unit == 2);
}

POE_TEST("Grid settles a lone ring without the ring bit into Ring1")
{
    RingSlots<int> rings;
    rings.Add({false, 90, 4}, 2);
    rings.Settle();
    POE_CHECK(rings.worn[0] && rings.worn[0]->unit == 2 && !rings.worn[1]);
}

POE_TEST("Grid settling preserves both ring assignments")
{
    RingSlots<int> rings;
    rings.Add({false, 100, 5}, 2);
    rings.Add({true, 90, 4}, 1);
    rings.Settle();
    POE_CHECK(rings.worn[0] && rings.worn[0]->unit == 1);
    POE_CHECK(rings.worn[1] && rings.worn[1]->unit == 2);
}

POE_TEST("Grid only recognises costume anchors from the Grid plugin and form range")
{
    POE_CHECK(IsCostumeAnchor("Grid Inventory.esp", 0x82B));
    POE_CHECK(IsCostumeAnchor("GRID INVENTORY.ESP", 0x84A));
    POE_CHECK(!IsCostumeAnchor("SkyrimPoE.esp", 0x82B));
    POE_CHECK(!IsCostumeAnchor("Grid Inventory.esp", 0x82A));
    POE_CHECK(!IsCostumeAnchor("Grid Inventory.esp", 0x84B));
}

POE_TEST("Grid handshake validates host sizes, ABI and every service")
{
    HostServices host{sizeof(HostServices), kABIVersion, []{}, []{return true;}, [](unsigned){return 1u;},
        []{return 0u;}, []{return 0u;}};
    HostReady ready{sizeof(HostReady), kABIVersion, &host};
    unsigned registrations = 0;
    auto submit = [&](const HostServices& seen) { ++registrations; return &seen == &host; };
    POE_CHECK(!HandleHostMessage("SKSE", kMsgHostReady, &ready, sizeof(ready), submit));
    POE_CHECK(!HandleHostMessage(kHostPluginName, 1, &ready, sizeof(ready), submit));
    POE_CHECK(!HandleHostMessage(kHostPluginName, kMsgHostReady, &ready, 0, submit));
    POE_CHECK(HandleHostMessage(kHostPluginName, kMsgHostReady, &ready, sizeof(ready), submit));
    POE_CHECK(registrations == 1);
    POE_CHECK(Compatible(&ready, sizeof(ready)));
    POE_CHECK(!Compatible(&ready, sizeof(ready)-1));
    --ready.structSize;
    POE_CHECK(!Compatible(&ready, sizeof(ready)));
    ++ready.structSize;
    ++host.abiVersion;
    POE_CHECK(!Compatible(&ready, sizeof(ready)));
    --host.abiVersion;
    host.RequestRebuild = nullptr;
    POE_CHECK(!Compatible(&ready, sizeof(ready)));
}

POE_TEST("Grid switches and AutoTest marker support an existing generation-one save")
{
    const auto config = LoadConfigFromString("[Grid]\nEnable=false\nEnableDrops=false\n");
    POE_CHECK(config.warnings.empty() && !config.config.gridEnabled && !config.config.gridDrops);
    std::istringstream marker("only=grid\nsave=items_final\nquit=true\n");
    const auto parsed = SkyrimPoE::Runtime::AutoTestMarker::ParseMarker(marker);
    POE_CHECK(parsed && parsed->gridOnly && parsed->UsesTestSession() && parsed->baselineSave == "items_final");
}
