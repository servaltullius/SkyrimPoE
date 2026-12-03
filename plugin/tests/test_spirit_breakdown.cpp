#include "test_harness.h"

#include "core/StatEngine.h"
#include "core/WeaponClass.h"

#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace
{
    nlohmann::json LoadP4bAnswers()
    {
        const auto path = std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "answers" / "p4b.json";
        std::ifstream ifs(path, std::ios::binary);
        POE_CHECK(ifs.good());
        return nlohmann::json::parse(ifs);
    }

    SkyrimPoE::Core::DataPack LoadGen1Pack()
    {
        SkyrimPoE::Core::DataPack pack;
        std::string error;
        POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json", &error));
        return pack;
    }
}

POE_TEST("StatEngine: base maximum Spirit excludes INI overrides and equipment")
{
    using namespace SkyrimPoE::Core;

    DataPack pack;
    POE_CHECK(pack.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen0" / "core.json"));
    Config config;
    config.spiritBase = 140;
    config.spiritMilestoneRewards = std::array{ 12u, 12u, 12u, 12u };

    Layer1Input input;
    input.achievementMask = 0x7;
    auto& shield = input.equippedGear[static_cast<std::size_t>(EquipSlot::OffHand)];
    shield.occupied = true;
    shield.isCrafted = true;
    shield.stats.flatSpirit = 40.0;

    StatEngine engine;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto before = engine.GetSnapshot();
    POE_CHECK(before->baseMaxSpirit == 200);
    POE_CHECK(before->maxSpirit == 216);

    input.achievementMask = 0xF;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto after = engine.GetSnapshot();
    POE_CHECK(after->baseMaxSpirit == 230);
    POE_CHECK(after->maxSpirit == 228);
}

POE_TEST("StatEngine: generation-one mana costs and support costMultiplier match p4b.json answer table")
{
    using namespace SkyrimPoE::Core;

    const auto pack = LoadGen1Pack();
    const auto answers = LoadP4bAnswers();
    const auto& costCases = answers.at("costs");
    POE_CHECK(!costCases.empty());

    Config config;
    config.enforceGemRequirements = false;

    std::size_t baseCases = 0;
    std::size_t multCases = 0;
    std::size_t comboCases = 0;

    for (const auto& entry : costCases) {
        const auto& inputJson = entry.at("input");
        const auto& expected = entry.at("expected");
        const double tolerance = entry.value("tolerance", 0.0);

        if (inputJson.contains("gemId")) {
            const auto gemId = inputJson.at("gemId").get<std::string>();
            const auto level = static_cast<std::uint8_t>(inputJson.at("level").get<int>());
            const double expectedMana = expected.at("manaCost").get<double>();

            Layer1Input l1;
            l1.gemGeneration = 1;
            l1.enforceGemReadiness = false;
            l1.slots[0] = { .slotIndex = 0, .occupied = true,
                .gem = { .instanceId = 1, .gemId = gemId, .level = level, .socketCount = 2 } };

            StatEngine engine;
            engine.SetLayer1(l1);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK_NEAR(snap->slotStats[0].poeManaCost, expectedMana, std::max(tolerance, 1e-9));
            ++baseCases;
        } else if (inputJson.contains("supportId")) {
            const auto supportId = inputJson.at("supportId").get<std::string>();
            const auto* supDef = pack.FindGem(supportId, 1);
            POE_CHECK(supDef && supDef->isSupport);
            const auto* supLv = supDef->GetLevel(1);
            POE_CHECK(supLv != nullptr);
            POE_CHECK_NEAR(supLv->costMultiplier, expected.at("costMultiplier").get<double>(),
                std::max(tolerance, 1e-9));
            ++multCases;
        } else if (inputJson.contains("activeId")) {
            const auto activeId = inputJson.at("activeId").get<std::string>();
            const auto level = static_cast<std::uint8_t>(inputJson.at("level").get<int>());
            const auto supportIds = inputJson.at("supportIds").get<std::vector<std::string>>();
            const double expectedFinal = expected.at("finalManaCost").get<double>();

            GemInstance gem{ .instanceId = 10, .gemId = activeId, .level = level,
                .socketCount = static_cast<std::uint8_t>(std::max<std::size_t>(2, supportIds.size())) };
            std::uint64_t nextId = 11;
            for (const auto& sid : supportIds) {
                gem.socketedGems.push_back({ .instanceId = nextId++, .gemId = sid, .level = 1, .socketCount = 0 });
            }

            Layer1Input l1;
            l1.gemGeneration = 1;
            l1.enforceGemReadiness = false;
            l1.slots[0] = { .slotIndex = 0, .occupied = true, .gem = gem };

            StatEngine engine;
            engine.SetLayer1(l1);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK_NEAR(snap->slotStats[0].poeManaCost, expectedFinal, std::max(tolerance, 1e-9));
            ++comboCases;
        }
    }

    POE_CHECK(baseCases > 0 && multCases == 19 && comboCases > 0);
    POE_CHECK(baseCases + multCases + comboCases == costCases.size());

    // 정답표 supportCompatibility 확인: Spell Echo는 Cascadable을 요구해 43종 가운데 Ice Nova에만 붙는다.
    std::vector<std::string> spellEchoCompatible;
    for (const auto& entry : answers.at("supportCompatibility")) {
        const auto& inp = entry.at("input");
        if (!inp.contains("supportId") || inp.at("supportId") != "sup.SpellEcho") {
            continue;
        }
        const auto activeId = inp.at("activeId").get<std::string>();
        const bool expectedCompat = entry.at("expected").at("compatible").get<bool>();
        POE_CHECK(pack.CanSupportApply("sup.SpellEcho", activeId, nullptr, 1) == expectedCompat);
        if (expectedCompat) {
            spellEchoCompatible.push_back(activeId);
        }
    }
    POE_CHECK(spellEchoCompatible == (std::vector<std::string>{ "gem.IceNova" }));

    // 호환되지 않는 Spell Echo를 Spark에 꽂아도 비용 배수(1.5)가 적용되지 않는다.
    Layer1Input incompatible;
    incompatible.gemGeneration = 1;
    incompatible.enforceGemReadiness = false;
    incompatible.slots[0] = { .slotIndex = 0, .occupied = true,
        .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 2,
            .socketedGems = { { .instanceId = 2, .gemId = "sup.SpellEcho", .level = 1, .socketCount = 0 } } } };
    StatEngine engine;
    engine.SetLayer1(incompatible);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    POE_CHECK_NEAR(engine.GetSnapshot()->slotStats[0].poeManaCost, 5.0, 1e-9);
}

POE_TEST("StatEngine: generation-one Spirit reservation, support additions and multi-instance meta gems match p4b.json")
{
    using namespace SkyrimPoE::Core;

    const auto pack = LoadGen1Pack();
    const auto answers = LoadP4bAnswers();
    const auto& spiritCases = answers.at("spirit");
    POE_CHECK(!spiritCases.empty());

    Config config;
    config.enforceGemRequirements = false;
    config.spiritBase = 100;

    std::size_t singleCases = 0;
    std::size_t supportCases = 0;
    std::size_t comboCases = 0;

    for (const auto& entry : spiritCases) {
        const auto& inp = entry.at("input");
        const auto& exp = entry.at("expected");

        if (inp.contains("gemId")) {
            const auto gemId = inp.at("gemId").get<std::string>();
            const auto level = static_cast<std::uint8_t>(inp.at("level").get<int>());
            const auto expectedSpirit = exp.at("spiritReservationFlat").get<std::uint32_t>();

            Layer1Input l1;
            l1.gemGeneration = 1;
            l1.enforceGemReadiness = false;
            l1.activeAuraMask = 1u;
            l1.slots[0] = { .slotIndex = 0, .occupied = true,
                .gem = { .instanceId = 1, .gemId = gemId, .level = level, .socketCount = 2 } };

            StatEngine engine;
            engine.SetLayer1(l1);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK(snap->slotStats[0].spiritCost == expectedSpirit);
            POE_CHECK(snap->requestedSpirit == expectedSpirit);
            POE_CHECK(snap->reservedSpirit == expectedSpirit);
            POE_CHECK(snap->effectiveActiveAuraMask == 1u);
            POE_CHECK(snap->slotStats[0].auraActive);

            const auto preview = engine.PreviewSpiritToggle(0, 1u, pack, config);
            POE_CHECK(preview.canReserve && preview.requestedSpirit == expectedSpirit &&
                      preview.reservedSpirit == expectedSpirit);
            ++singleCases;
        } else if (inp.contains("supportId")) {
            const auto supportId = inp.at("supportId").get<std::string>();
            const auto* supDef = pack.FindGem(supportId, 1);
            POE_CHECK(supDef && supDef->isSupport && supDef->GetLevel(1));
            POE_CHECK(supDef->GetLevel(1)->spiritReservationAddition == exp.at("extraSpiritFlat").get<std::uint32_t>());
            ++supportCases;
        } else if (inp.contains("gems")) {
            const auto expectedTotal = exp.at("totalSpiritReserved").get<std::uint32_t>();
            Layer1Input l1;
            l1.gemGeneration = 1;
            l1.enforceGemReadiness = false;
            std::uint64_t nextId = 1;
            std::size_t slotIdx = 0;
            for (const auto& g : inp.at("gems")) {
                GemInstance inst{ .instanceId = nextId++, .gemId = g.at("gemId").get<std::string>(),
                    .level = static_cast<std::uint8_t>(g.at("level").get<int>()), .socketCount = 2 };
                for (const auto& sid : g.at("supports")) {
                    inst.socketedGems.push_back({ .instanceId = nextId++, .gemId = sid.get<std::string>(),
                        .level = 1, .socketCount = 0 });
                }
                l1.slots[slotIdx] = { .slotIndex = static_cast<std::uint8_t>(slotIdx), .occupied = true, .gem = std::move(inst) };
                l1.activeAuraMask |= static_cast<std::uint16_t>(1u << slotIdx);
                ++slotIdx;
            }

            StatEngine engine;
            engine.SetLayer1(l1);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK(snap->requestedSpirit == expectedTotal);
            POE_CHECK(snap->reservedSpirit == expectedTotal);
            POE_CHECK(snap->effectiveActiveAuraMask == l1.activeAuraMask);
            const auto preview = engine.PreviewSpiritToggle(0, l1.activeAuraMask, pack, config);
            POE_CHECK(preview.canReserve && preview.requestedSpirit == expectedTotal &&
                      preview.reservedSpirit == expectedTotal);
            ++comboCases;
        }
    }

    POE_CHECK(singleCases == 18 && supportCases == 1 && comboCases == 3);
    POE_CHECK(singleCases + supportCases + comboCases == spiritCases.size());

    // CoC 두 칸은 둘 다 예약하고, 가용 Spirit이 모자라면 높은 칸부터 끄고 요청은 남긴다(복구도 자동).
    {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.enforceGemReadiness = false;
        l1.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2 } };
        l1.slots[2] = { .slotIndex = 2, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2 } };
        l1.activeAuraMask = static_cast<std::uint16_t>((1u << 0) | (1u << 2));
        l1.passives.flatSpirit = 100.0;  // maxSpirit = 200

        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto both = engine.GetSnapshot();
        POE_CHECK(both->maxSpirit == 200 && both->requestedSpirit == 200 && both->reservedSpirit == 200);
        POE_CHECK(both->effectiveActiveAuraMask == l1.activeAuraMask);
        POE_CHECK(both->slotStats[0].spiritCost == 100 && both->slotStats[0].auraActive);
        POE_CHECK(both->slotStats[2].spiritCost == 100 && both->slotStats[2].auraActive);

        // Spirit이 130으로 줄면 높은 칸(2)이 꺼지고 칸 0만 남는다(요청 200은 유지).
        l1.passives.flatSpirit = 30.0;  // maxSpirit = 130
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto tight = engine.GetSnapshot();
        POE_CHECK(tight->maxSpirit == 130 && tight->requestedSpirit == 200 && tight->reservedSpirit == 100);
        POE_CHECK(tight->effectiveActiveAuraMask == (1u << 0));
        POE_CHECK(tight->slotStats[0].auraActive && !tight->slotStats[2].auraActive);

        // 다시 200이 되면 꺼졌던 칸 2가 저절로 돌아온다.
        l1.passives.flatSpirit = 100.0;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto restored = engine.GetSnapshot();
        POE_CHECK(restored->reservedSpirit == 200 && restored->effectiveActiveAuraMask == l1.activeAuraMask);
    }

    // P4b-4 R5: 전령은 맞는 무기를 들었을 때만 예약·활성된다. 벗으면 예약이 풀리고, 요청은 남아 다시 들면 돌아온다.
    {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.enforceGemReadiness = false;
        l1.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.HeraldOfIce", .level = 1, .socketCount = 2 } };
        l1.slots[0].gem.socketedGems.push_back({ .instanceId = 2, .gemId = "sup.DeadlyHerald", .level = 1, .socketCount = 0 });
        l1.activeAuraMask = 1u;
        StatEngine engine;
        const auto rebuild = [&](std::unordered_set<std::string> types) {
            l1.mainHandPoeTypes = std::move(types);
            engine.SetLayer1(l1);
            POE_CHECK(engine.RebuildIfDirty(pack, config));
            return engine.GetSnapshot();
        };
        const auto armed = rebuild(PoeWeaponTypes(SkyrimWeaponKind::OneHandSword));
        POE_CHECK(armed->reservedSpirit == 50 && armed->effectiveActiveAuraMask == 1u && armed->weaponBlockedAuraMask == 0);
        for (const auto kind : { SkyrimWeaponKind::HandToHand, SkyrimWeaponKind::NotAWeapon }) {
            const auto bare = rebuild(PoeWeaponTypes(kind));
            POE_CHECK(bare->reservedSpirit == 0 && bare->requestedSpirit == 50 && bare->effectiveActiveAuraMask == 0);
            POE_CHECK(bare->weaponBlockedAuraMask == 1u && !bare->slotStats[0].auraActive);
            POE_CHECK(engine.PreviewSpiritToggle(0, 1u, pack, config).weaponBlocked);
        }
        const auto again = rebuild(PoeWeaponTypes(SkyrimWeaponKind::Bow));
        POE_CHECK(again->reservedSpirit == 50 && again->slotStats[0].auraActive);
        POE_CHECK(!engine.PreviewSpiritToggle(0, 1u, pack, config).weaponBlocked);
    }

    // CoEA 두 칸도 CanHaveMultipleOngoingSkillInstances이므로 둘 다 예약된다.
    {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.enforceGemReadiness = false;
        l1.slots[1] = { .slotIndex = 1, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.CastOnElementalAilment", .level = 1, .socketCount = 2 } };
        l1.slots[4] = { .slotIndex = 4, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "gem.CastOnElementalAilment", .level = 1, .socketCount = 2 } };
        l1.activeAuraMask = static_cast<std::uint16_t>((1u << 1) | (1u << 4));
        l1.passives.flatSpirit = 100.0;

        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->requestedSpirit == 200 && snap->reservedSpirit == 200);
        POE_CHECK(snap->effectiveActiveAuraMask == l1.activeAuraMask);
    }

    // CanHaveMultipleOngoingSkillInstances가 없는 같은 젬은 높은 레벨 하나만 예약한다.
    {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.enforceGemReadiness = false;
        l1.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.HeraldOfIce", .level = 1, .socketCount = 2 } };
        l1.slots[3] = { .slotIndex = 3, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "gem.HeraldOfIce", .level = 5, .socketCount = 2 } };
        l1.slots[4] = { .slotIndex = 4, .occupied = true,
            .gem = { .instanceId = 3, .gemId = "gem.IronWard", .level = 1, .socketCount = 2 } };
        l1.slots[5] = { .slotIndex = 5, .occupied = true,
            .gem = { .instanceId = 4, .gemId = "gem.IronWard", .level = 1, .socketCount = 2 } };
        l1.activeAuraMask = static_cast<std::uint16_t>((1u << 0) | (1u << 3) | (1u << 4) | (1u << 5));

        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->requestedSpirit == 60 && snap->reservedSpirit == 60);
        POE_CHECK(snap->effectiveActiveAuraMask == static_cast<std::uint16_t>((1u << 3) | (1u << 4)));
    }

    // Deadly Herald 중복 소켓 1회만 가산, 전령 예약 효율 적용, 비전령(IronWard·CoC)에는 가산되지 않음.
    {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.enforceGemReadiness = false;
        l1.passives.heraldReservationEfficiencyPct = 100.0;  // (30 + 20) / 2.0 = 25
        l1.passives.flatSpirit = 100.0;
        l1.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.HeraldOfIce", .level = 1, .socketCount = 2,
                .socketedGems = {
                    { .instanceId = 2, .gemId = "sup.DeadlyHerald", .level = 1, .socketCount = 0 },
                    { .instanceId = 3, .gemId = "sup.DeadlyHerald", .level = 1, .socketCount = 0 }
                } } };
        l1.slots[1] = { .slotIndex = 1, .occupied = true,
            .gem = { .instanceId = 4, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2,
                .socketedGems = { { .instanceId = 5, .gemId = "sup.DeadlyHerald", .level = 1, .socketCount = 0 } } } };
        l1.activeAuraMask = static_cast<std::uint16_t>((1u << 0) | (1u << 1));

        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->slotStats[0].spiritCost == 25);
        POE_CHECK(snap->slotStats[1].spiritCost == 100);
        POE_CHECK(snap->reservedSpirit == 125);
    }

    // 기본값(enforceGemReadiness=true)에서는 미준비 세대 1 젬이 켜지지 않는다(P4b-4부터 예약 젬은 모두 ready라 견본은 뼈 박살).
    {
        Layer1Input l1;
        l1.gemGeneration = 1;
        l1.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.Boneshatter", .level = 1, .socketCount = 2 } };
        l1.activeAuraMask = 1u;

        StatEngine engine;
        engine.SetLayer1(l1);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->reservedSpirit == 0 && snap->effectiveActiveAuraMask == 0);
        POE_CHECK(!engine.PreviewSpiritToggle(0, 1u, pack, config).canReserve);
    }
}
