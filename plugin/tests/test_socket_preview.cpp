#include "test_harness.h"

#include "core/GemHelp.h"
#include "core/GemTransaction.h"
#include "core/StatEngine.h"

#include <filesystem>
#include <string>
#include <vector>

namespace
{
    using namespace SkyrimPoE::Core;

    const DataPack& Pack()
    {
        static const DataPack pack = [] {
            DataPack loaded;
            std::string error;
            POE_CHECK(loaded.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json", &error));
            return loaded;
        }();
        return pack;
    }

    // 화면 칸이 보이는 수치(UiBridge SerializeComputedStats)와 그 바탕.
    std::vector<double> Shown(const StatSnapshot& snap, std::size_t slot)
    {
        const auto& s = snap.slotStats[slot];
        return { s.baseHitDamage.TotalAverage(), s.EffectiveCritChancePct(), s.poeManaCost, s.poeLifeCost, s.areaMult,
            s.cooldownSec, static_cast<double>(s.spiritCost), s.auraActive ? 1.0 : 0.0, static_cast<double>(s.projectileCount),
            static_cast<double>(s.chainCount), s.afterChainDamageMult, static_cast<double>(s.pierceCount),
            s.forkEnabled ? 1.0 : 0.0, static_cast<double>(s.spellRepeatCount), s.castSpeedMult, s.attackSpeedMult,
            static_cast<double>(snap.reservedSpirit), static_cast<double>(snap.effectiveActiveAuraMask) };
    }

    GemInstance Support(const std::string& id) { return { .instanceId = 90, .gemId = id, .level = 1, .socketCount = 0 }; }
}

POE_TEST("Socket preview equals the numbers after the support is really socketed, for every skill and support")
{
    const auto& pack = Pack();
    Config config;
    Layer1Input l1;
    l1.exileLevel = 60;
    l1.gemGeneration = 1;
    l1.passives.flatStr = l1.passives.flatDex = l1.passives.flatInt = 400.0;
    l1.passives.flatMana = 200.0;
    l1.passives.flatSpirit = 60.0;
    l1.slots[7] = { .slotIndex = 7, .occupied = true,
        .gem = { .instanceId = 8, .gemId = "gem.HeraldOfIce", .level = 1, .socketCount = 2 } };
    // 충전·분노처럼 전투 중에만 붙는 값(층 ②)도 지금 화면의 수치에 들어 있다. 미리 계산도 같아야 한다.
    Layer2Input l2;
    l2.charges = { 0, 3, 3 };

    std::size_t pairs = 0, changed = 0, conditional = 0;
    for (const auto& [id, def] : pack.AllGems()) {
        if (def.isSupport || !GemForms::AllowsExecution(1, id)) continue;
        l1.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = id, .level = 10, .socketCount = 3,
                .socketedGems = { { .instanceId = 2, .gemId = "sup.MagnifiedArea1", .level = 1, .socketCount = 0 } } } };
        l1.activeAuraMask = 0x81;  // 켤 수 없는 스킬이면 0번 비트는 쓰이지 않는다
        StatEngine engine;
        engine.SetLayer1(l1);
        engine.SetLayer2(l2);
        POE_CHECK(engine.RebuildIfDirty(pack, config));
        const auto now = engine.GetSnapshot();
        StatEngine calm;
        calm.SetLayer1(l1);
        POE_CHECK(calm.RebuildIfDirty(pack, config));
        conditional += Shown(*now, 0) != Shown(*calm.GetSnapshot(), 0);

        for (const auto& [supportId, support] : pack.AllGems()) {
            if (!support.isSupport ||
                !GemTransaction::EvaluateSupportForSlot(l1.slots[0], supportId, pack, 1, true).ok) continue;
            const auto preview = engine.PreviewSocket(0, Support(supportId), pack, config);
            POE_CHECK(preview && engine.GetSnapshot() == now && !engine.IsDirty());

            auto socketed = l1;
            socketed.slots[0].gem.socketedGems.push_back(Support(supportId));
            StatEngine real;
            real.SetLayer1(socketed);
            real.SetLayer2(l2);
            POE_CHECK(real.RebuildIfDirty(pack, config));
            POE_CHECK(Shown(*preview, 0) == Shown(*real.GetSnapshot(), 0));
            ++pairs;
            changed += Shown(*preview, 0) != Shown(*now, 0);
        }
    }
    POE_CHECK(pairs > 100 && changed > 80 && conditional > 0);
}

POE_TEST("Socket preview answers only for an occupied slot with a free socket")
{
    Config config;
    Layer1Input l1;
    l1.gemGeneration = 1;
    l1.slots[0] = { .slotIndex = 0, .occupied = true,
        .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 1,
            .socketedGems = { Support("sup.Pierce1") } } };
    l1.slots[1] = { .slotIndex = 1, .occupied = true,
        .gem = { .instanceId = 2, .gemId = "gem.Spark", .level = 1, .socketCount = 1 } };
    StatEngine engine;
    engine.SetLayer1(l1);
    POE_CHECK(engine.RebuildIfDirty(Pack(), config));
    POE_CHECK(!engine.PreviewSocket(0, Support("sup.Fork"), Pack(), config));
    POE_CHECK(engine.PreviewSocket(1, Support("sup.Fork"), Pack(), config));
    POE_CHECK(!engine.PreviewSocket(2, Support("sup.Fork"), Pack(), config));
    POE_CHECK(!engine.PreviewSocket(kSkillSlotCount, Support("sup.Fork"), Pack(), config));
}

POE_TEST("Every ready support gem has a short effect line filled from pack data")
{
    std::size_t supports = 0;
    for (const auto& [id, def] : Pack().AllGems()) {
        const auto text = BuildGemEffectText(def, 1);
        POE_CHECK(def.isSupport != text.empty());
        POE_CHECK(text.find_first_of("{}?") == std::string::npos);
        supports += def.isSupport;
    }
    POE_CHECK(supports == 26);
    const auto effect = [](const char* id) { return BuildGemEffectText(*Pack().FindGem(id, 1), 1); };
    POE_CHECK(effect("sup.ControlledDestruction") == "주문 피해 +25%, 치명타 없음");
    POE_CHECK(effect("sup.DeadlyHerald") == "전령 피해 +30%, 정신력 +20");
    POE_CHECK(effect("sup.FistOfWar1") == "6초마다 강공격 강화");
}
