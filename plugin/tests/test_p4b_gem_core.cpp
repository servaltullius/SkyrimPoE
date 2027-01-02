#include "test_harness.h"

#include "core/CleanupVerification.h"
#include "core/DataPack.h"
#include "core/ElementalInfusions.h"
#include "core/GemForms.h"
#include "core/GemTransaction.h"
#include "core/NativeBinding.h"
#include "core/TreeVersion.h"
#include "core/UncutGems.h"
#include "core/InputAssignment.h"
#include "core/SaveRecordFormat.h"
#include "runtime/UncutFormTables.generated.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

using namespace SkyrimPoE::Core;

namespace
{
    nlohmann::json LoadJsonFile(const std::filesystem::path& path)
    {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            throw std::runtime_error("Failed to open JSON file: " + path.string());
        }
        return nlohmann::json::parse(ifs);
    }

    DataPack LoadGen1Pack()
    {
        DataPack pack;
        std::string err;
        const auto packPath = std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json";
        if (!pack.LoadFromFile(packPath, &err)) {
            throw std::runtime_error("Failed to load gen1 core.json: " + err);
        }
        return pack;
    }

    nlohmann::json LoadP4bAnswers()
    {
        return LoadJsonFile(std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "answers" / "p4b.json");
    }

    std::array<SkillSlot, kSkillSlotCount> MakeEmptySlots()
    {
        std::array<SkillSlot, kSkillSlotCount> slots{};
        for (std::size_t i = 0; i < slots.size(); ++i) {
            slots[i].slotIndex = static_cast<std::uint8_t>(i);
        }
        return slots;
    }

    const GemReadyCheck kAllGen1Ready = [](std::string_view) { return true; };
    // P3-1 뒤 다섯 메타·버프 젬이 ready라, 미준비 거절은 준비 판정을 명시적으로 넘겨 확인한다.
    const GemReadyCheck kNoGen1Ready = [](std::string_view) { return false; };

    class MockGen1GemInventory final : public IGemInventoryAdapter
    {
    public:
        std::unordered_map<std::string, int> plainCounts;
        std::unordered_map<std::uint16_t, GemInstance> trackedByUid;
        std::uint16_t nextUid = 0x5001;
        mutable int peekCalls = 0;
        int takeCalls = 0;
        int returnCalls = 0;

        std::optional<GemInstance> PeekTrackedGem(const InventoryItemKey& key) const override
        {
            ++peekCalls;
            if (!key.IsValid()) {
                return std::nullopt;
            }
            const auto it = trackedByUid.find(key.uniqueId);
            if (it == trackedByUid.end()) {
                return std::nullopt;
            }
            return it->second;
        }

        std::optional<GemInstance> TakeGem(
            const InventoryItemKey& key,
            std::string_view fallbackGemId,
            std::uint8_t defaultSockets,
            std::uint64_t& nextInstanceId) override
        {
            ++takeCalls;
            if (key.IsValid()) {
                const auto it = trackedByUid.find(key.uniqueId);
                if (it == trackedByUid.end()) {
                    return std::nullopt;
                }
                GemInstance out = std::move(it->second);
                trackedByUid.erase(it);
                return out;
            }
            const std::string gid(fallbackGemId);
            if (plainCounts[gid] <= 0) {
                return std::nullopt;
            }
            --plainCounts[gid];
            GemInstance fresh;
            fresh.instanceId = nextInstanceId++;
            fresh.gemId = gid;
            fresh.level = 1;
            fresh.socketCount = defaultSockets;
            return fresh;
        }

        std::optional<InventoryItemKey> ReturnGem(GemInstance gem) override
        {
            ++returnCalls;
            const std::uint16_t uid = nextUid++;
            trackedByUid[uid] = std::move(gem);
            return InventoryItemKey{ 0x14, uid };
        }
    };

    class FaultInjectableUncutAdapter final : public IUncutGemInventoryAdapter
    {
    public:
        std::unordered_map<std::string, std::int32_t> uncutCounts;
        std::unordered_map<std::string, std::int32_t> plainGemCounts;
        std::unordered_map<std::string, std::int32_t> orphanGemCounts;  // 실물은 늘었으나 장부 번호 없는 젬
        std::unordered_map<std::uint16_t, GemInstance> trackedByUid;
        std::uint16_t nextUid = 0x6001;

        // 실패 주입 플래그
        bool failRemoveUncut = false;
        bool failAddUncut = false;
        bool failRemovePlain = false;
        bool failAddPlain = false;
        bool failAddTrackedNoItem = false;       // 실물 자체가 들어가지 않음(수량 불변)
        bool failAddTrackedMissingLedger = false; // 실물 수량은 +1 늘었으나 장부에 번호가 없음(결정 235)
        bool failSetTrackedLevel = false;
        int removePlainCalls = 0;
        int addPlainCalls = 0;
        int addTrackedCalls = 0;
        int setTrackedLevelCalls = 0;
        int failRemovePlainOnCall = 0;  // >0이면 해당 번째 RemovePlainGem 호출에서만 실패

        std::int32_t CountUncutGem(UncutGemSpec uncut) const override
        {
            const auto id = FormatUncutContentId(uncut);
            const auto it = uncutCounts.find(id);
            return it == uncutCounts.end() ? 0 : it->second;
        }

        std::int32_t CountGemForm(std::string_view gemId) const override
        {
            const std::string key(gemId);
            std::int32_t total = 0;
            if (const auto it = plainGemCounts.find(key); it != plainGemCounts.end()) {
                total += it->second;
            }
            if (const auto it = orphanGemCounts.find(key); it != orphanGemCounts.end()) {
                total += it->second;
            }
            for (const auto& [uid, inst] : trackedByUid) {
                (void)uid;
                if (inst.gemId == gemId) {
                    ++total;
                }
            }
            return total;
        }

        std::int32_t CountPlainGem(std::string_view gemId) const override
        {
            const auto it = plainGemCounts.find(std::string(gemId));
            return it == plainGemCounts.end() ? 0 : it->second;
        }

        void RemoveUncutGem(UncutGemSpec uncut) override
        {
            if (failRemoveUncut) {
                return;
            }
            const auto id = FormatUncutContentId(uncut);
            if (uncutCounts[id] > 0) {
                --uncutCounts[id];
            }
        }

        void AddUncutGem(UncutGemSpec uncut) override
        {
            if (failAddUncut) {
                return;
            }
            const auto id = FormatUncutContentId(uncut);
            ++uncutCounts[id];
        }

        void RemovePlainGem(std::string_view gemId) override
        {
            ++removePlainCalls;
            if (failRemovePlain || (failRemovePlainOnCall > 0 && removePlainCalls == failRemovePlainOnCall)) {
                return;
            }
            const std::string key(gemId);
            if (orphanGemCounts[key] > 0) {
                --orphanGemCounts[key];
                return;
            }
            if (plainGemCounts[key] > 0) {
                --plainGemCounts[key];
            }
        }

        void AddPlainGem(std::string_view gemId) override
        {
            ++addPlainCalls;
            if (failAddPlain) {
                return;
            }
            ++plainGemCounts[std::string(gemId)];
        }

        void AddTrackedGem(GemInstance gem) override
        {
            ++addTrackedCalls;
            if (failAddTrackedNoItem) {
                return;
            }
            if (failAddTrackedMissingLedger) {
                ++orphanGemCounts[gem.gemId];
                return;
            }
            const std::uint16_t uid = nextUid++;
            trackedByUid[uid] = std::move(gem);
        }

        std::optional<GemInstance> FindTrackedGem(const InventoryItemKey& key) const override
        {
            if (!key.IsValid() || key.ownerFormId != 0x14) {
                return std::nullopt;
            }
            const auto it = trackedByUid.find(key.uniqueId);
            if (it == trackedByUid.end()) {
                return std::nullopt;
            }
            return it->second;
        }

        std::optional<InventoryItemKey> FindTrackedKeyByInstanceId(std::uint64_t instanceId) const override
        {
            for (const auto& [uid, inst] : trackedByUid) {
                if (inst.instanceId == instanceId) {
                    return InventoryItemKey{ 0x14, uid };
                }
            }
            return std::nullopt;
        }

        void SetTrackedGemLevel(const InventoryItemKey& key, std::uint8_t newLevel) override
        {
            ++setTrackedLevelCalls;
            if (failSetTrackedLevel || !key.IsValid() || key.ownerFormId != 0x14) {
                return;
            }
            if (const auto it = trackedByUid.find(key.uniqueId); it != trackedByUid.end()) {
                it->second.level = newLevel;
                it->second.xp = 0;
            }
        }
    };
}

POE_TEST("P4b-1 answers: supportCompatibility, meta eligible spells, gemFamily, and uncutGems match p4b.json")
{
    const DataPack pack = LoadGen1Pack();
    const nlohmann::json answers = LoadP4bAnswers();

    // 1. supportCompatibility (24 supports × 26 actives + 2 meta eligible spell sets)
    std::size_t pairCount = 0;
    std::size_t metaCount = 0;
    std::vector<std::string> spellEchoCompatible;
    for (const auto& row : answers.at("supportCompatibility")) {
        const auto& inp = row.at("input");
        const auto& exp = row.at("expected");
        if (inp.contains("supportId")) {
            const auto supId = inp.at("supportId").get<std::string>();
            const auto actId = inp.at("activeId").get<std::string>();
            const bool expected = exp.at("compatible").get<bool>();
            const bool actual = pack.CanSupportApply(supId, actId, nullptr, 1);
            POE_CHECK(actual == expected);
            if (supId == "sup.SpellEcho" && actual) {
                spellEchoCompatible.push_back(actId);
            }
            ++pairCount;
        } else {
            const auto metaId = inp.at("metaGemId").get<std::string>();
            const auto* metaDef = pack.FindGem(metaId, 1);
            POE_CHECK(metaDef != nullptr);
            const auto* hidden = GemTransaction::FindMetaHiddenSupport(*metaDef);
            POE_CHECK(hidden != nullptr);
            POE_CHECK(hidden->grantedEffectId == inp.at("hiddenSupportEffectId").get<std::string>());

            std::vector<std::string> actualEligible;
            for (const auto& cand : inp.at("candidateActiveIds")) {
                const auto cid = cand.get<std::string>();
                const auto* cdef = pack.FindGem(cid, 1);
                POE_CHECK(cdef != nullptr);
                // 결정 299로 수제 주문은 메타에 담지 않지만, 숨은 보조 필터 자체는 PoB 정답표의 유형 집합으로 검증한다.
                if (!cdef->isSupport && cdef->kind != GemKind::Trigger &&
                    GemTransaction::CanMetaSocketNativeSpell(*metaDef, cdef->skillTypes)) {
                    actualEligible.push_back(cid);
                }
            }
            std::ranges::sort(actualEligible);
            auto expectedEligible = exp.at("eligibleSpellIds").get<std::vector<std::string>>();
            std::ranges::sort(expectedEligible);
            POE_CHECK(actualEligible == expectedEligible);
            ++metaCount;
        }
    }
    POE_CHECK(pairCount == 26 * 28);
    POE_CHECK(metaCount == 2);
    // Spell Echo는 Cascadable을 요구해 Ice Nova에만 붙는다.
    POE_CHECK(spellEchoCompatible == (std::vector<std::string>{ "gem.IceNova" }));

    // 2. gemFamilyConflicts
    const auto& famRow = answers.at("gemFamilyConflicts").at(0);
    const auto& famMap = famRow.at("expected").at("familiesBySupport");
    std::set<std::string> distinctFamilies;
    for (const auto& [supId, expectedFamily] : famMap.items()) {
        const auto* supDef = pack.FindGem(supId, 1);
        POE_CHECK(supDef != nullptr && supDef->isSupport);
        POE_CHECK(supDef->gemFamily == expectedFamily.get<std::string>());
        distinctFamilies.insert(supDef->gemFamily);
    }
    POE_CHECK(distinctFamilies.size() == famRow.at("expected").at("distinctFamilyCount").get<std::size_t>());
    const std::vector<std::vector<std::string>> expectedConflicts{
        { "sup.Multishot1", "sup.Multishot2" }, { "sup.Pierce1", "sup.Pierce2" },
        { "sup.Aftershock1", "sup.Aftershock2" }, { "sup.RapidCasting1", "sup.RapidCasting2" },
        { "sup.EnduringImpact1", "sup.EnduringImpact2" },
    };
    POE_CHECK(famRow.at("expected").at("conflictPairs") == expectedConflicts);

    // 3. uncutGems (42 specs)
    const auto& uncutRows = answers.at("uncutGems");
    POE_CHECK(uncutRows.size() == kUncutGemSpecCount);
    for (const auto& row : uncutRows) {
        const auto& inp = row.at("input");
        const auto kindStr = inp.at("uncutKind").get<std::string>();
        const auto level = static_cast<std::uint8_t>(inp.at("uncutLevel").get<int>());
        UncutGemKind kind = UncutGemKind::Skill;
        if (kindStr == "support") kind = UncutGemKind::Support;
        else if (kindStr == "spirit") kind = UncutGemKind::Spirit;
        const UncutGemSpec spec{ kind, level };
        POE_CHECK(IsValidUncutGemSpec(spec));

        const auto actualIds = UncutGems::ListEngravableGems(spec, pack, /*readyOnly=*/false);
        auto expectedIds = row.at("expected").at("engravableGemIds").get<std::vector<std::string>>();
        std::ranges::sort(expectedIds);
        POE_CHECK(actualIds == expectedIds);
    }

    // 4. AllUncutGemSpecs 왕복 및 잘못된 콘텐츠 ID 거절
    POE_CHECK(AllUncutGemSpecs().size() == 42);
    for (const auto& spec : AllUncutGemSpecs()) {
        const auto id = FormatUncutContentId(spec);
        const auto parsed = ParseUncutContentId(id);
        POE_CHECK(parsed.has_value() && *parsed == spec);
    }
    for (const std::string_view bad : {
             "", "uncut.Skill0", "uncut.Skill01", "uncut.Skill21", "uncut.Skill1a",
             "uncut.Support0", "uncut.Support6", "uncut.Spirit0", "uncut.Spirit3",
             "uncut.Spirit21", "uncut.Other1", "gem.Spark" }) {
        POE_CHECK(!ParseUncutContentId(bad).has_value());
    }
}

POE_TEST("P4b-1 gen1 default sockets are 2, auras and heralds accept supports, and gemFamily duplicates are rejected per skill")
{
    const DataPack pack = LoadGen1Pack();

    // 결정 270: 세대 1 기본 소켓 2칸, 세대 0은 INI 값 유지(최대 5)
    POE_CHECK(GemTransaction::DefaultStarterSockets(0, 3) == 3);
    POE_CHECK(GemTransaction::DefaultStarterSockets(0, 5) == 5);
    POE_CHECK(GemTransaction::DefaultStarterSockets(0, 9) == 5);
    POE_CHECK(GemTransaction::DefaultStarterSockets(1, 3) == 2);
    POE_CHECK(GemTransaction::DefaultStarterSockets(1, 5) == 2);

    POE_CHECK(!GemTransaction::SupportsSubSockets(GemKind::Aura, 0));
    POE_CHECK(!GemTransaction::SupportsSubSockets(GemKind::Herald, 0));
    POE_CHECK(GemTransaction::SupportsSubSockets(GemKind::Aura, 1));
    POE_CHECK(GemTransaction::SupportsSubSockets(GemKind::Herald, 1));
    POE_CHECK(GemTransaction::SupportsSubSockets(GemKind::Trigger, 1));
    POE_CHECK(!GemTransaction::SupportsSubSockets(GemKind::Support, 1));

    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    inv.plainCounts["gem.Spark"] = 1;
    inv.plainCounts["gem.Fireball"] = 1;
    inv.plainCounts["gem.HeraldOfIce"] = 1;
    inv.plainCounts["sup.Multishot1"] = 3;
    inv.plainCounts["sup.Chain1"] = 2;
    inv.plainCounts["sup.Pierce1"] = 2;
    inv.plainCounts["sup.DeadlyHerald"] = 1;

    constexpr std::uint8_t gen1Sockets = GemTransaction::DefaultStarterSockets(1, 3);
    static_assert(gen1Sockets == 2);

    // Spark 장착 -> 2소켓
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.Spark", gen1Sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(slots[0].occupied && slots[0].gem.socketCount == 2);

    // Fireball 장착 -> 2소켓
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 1, {}, "gem.Fireball", gen1Sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(slots[1].occupied && slots[1].gem.socketCount == 2);

    // HeraldOfIce 장착 -> 2소켓 + DeadlyHerald 호환 장착 성공
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 2, {}, "gem.HeraldOfIce", gen1Sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(slots[2].occupied && slots[2].gem.socketCount == 2);
    POE_CHECK(GemTransaction::SocketSubGem(slots, nextId, 2, -1, {}, "sup.DeadlyHerald", gen1Sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(slots[2].gem.socketedGems.size() == 1 && slots[2].gem.socketedGems[0].gemId == "sup.DeadlyHerald");
    POE_CHECK(slots[2].gem.socketedGems[0].level == 1 && slots[2].gem.socketedGems[0].socketCount == 0);

    // Spark에 보조 1개 장착 후 같은 보조 중복 거절(실물 미소모)
    POE_CHECK(GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "sup.Multishot1", gen1Sockets, pack, inv, 1, kAllGen1Ready).ok);
    const int beforeDupTakes = inv.takeCalls;
    const auto dupSame = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "sup.Multishot1", gen1Sockets, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!dupSame.ok && dupSame.message.find("같은 계열") != std::string::npos);
    POE_CHECK(inv.takeCalls == beforeDupTakes && inv.plainCounts["sup.Multishot1"] == 2);

    // 다른 스킬 칸(Fireball)에는 같은 보조 장착 허용
    POE_CHECK(GemTransaction::SocketSubGem(slots, nextId, 1, -1, {}, "sup.Multishot1", gen1Sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(inv.plainCounts["sup.Multishot1"] == 1);

    // Spark 2번째 소켓 채운 뒤 3번째 보조 거절(소켓 상한 2칸)
    POE_CHECK(GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "sup.Chain1", gen1Sockets, pack, inv, 1, kAllGen1Ready).ok);
    const int beforeFullTakes = inv.takeCalls;
    const auto thirdSup = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "sup.Pierce1", gen1Sockets, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!thirdSup.ok && inv.takeCalls == beforeFullTakes && inv.plainCounts["sup.Pierce1"] == 2);

    // 서로 다른 ID지만 같은 gemFamily를 가진 두 보조 젬 충돌 검증(메모리 JSON 사본에서 sup.Pierce1의 gemFamily를 "Chain"으로 설정)
    auto coreJson = LoadJsonFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json");
    coreJson["gems"]["sup.Pierce1"]["source"]["gemFamily"] = "Chain";
    DataPack sameFamilyPack;
    POE_CHECK(sameFamilyPack.LoadFromJsonString(coreJson.dump()));

    auto famSlots = MakeEmptySlots();
    MockGen1GemInventory famInv;
    famInv.plainCounts["gem.Spark"] = 1;
    famInv.plainCounts["gem.Fireball"] = 1;
    famInv.plainCounts["sup.Chain1"] = 2;
    famInv.plainCounts["sup.Pierce1"] = 2;
    POE_CHECK(GemTransaction::EquipSkillGem(famSlots, nextId, 0, {}, "gem.Spark", 2, sameFamilyPack, famInv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::EquipSkillGem(famSlots, nextId, 1, {}, "gem.Fireball", 2, sameFamilyPack, famInv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::SocketSubGem(famSlots, nextId, 0, -1, {}, "sup.Chain1", 2, sameFamilyPack, famInv, 1, kAllGen1Ready).ok);

    // 같은 스킬 칸에 다른 ID("sup.Pierce1")지만 같은 계열("Chain") 거절 + 인벤토리 미소모
    const int famTakesBefore = famInv.takeCalls;
    const auto famDup = GemTransaction::SocketSubGem(famSlots, nextId, 0, -1, {}, "sup.Pierce1", 2, sameFamilyPack, famInv, 1, kAllGen1Ready);
    POE_CHECK(!famDup.ok && famDup.message.find("같은 계열") != std::string::npos);
    POE_CHECK(famInv.takeCalls == famTakesBefore && famInv.plainCounts["sup.Pierce1"] == 2);

    // 다른 스킬 칸(Fireball)에는 같은 계열 허용
    POE_CHECK(GemTransaction::SocketSubGem(famSlots, nextId, 1, -1, {}, "sup.Pierce1", 2, sameFamilyPack, famInv, 1, kAllGen1Ready).ok);
    POE_CHECK(famInv.plainCounts["sup.Pierce1"] == 1);
}

POE_TEST("P4b-1 gen1 meta gem unified sockets: mixed spells and supports, hidden Triggered exclusion, orphan support status, and guards")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    inv.plainCounts["gem.CastOnCriticalStrike"] = 2;
    inv.plainCounts["gem.CastOnElementalAilment"] = 1;
    inv.plainCounts["gem.Spark"] = 2;
    inv.plainCounts["gem.IceNova"] = 2;
    inv.plainCounts["gem.Boneshatter"] = 1;
    inv.plainCounts["sup.Multishot1"] = 2;
    inv.plainCounts["sup.SpellEcho"] = 2;
    inv.plainCounts["sup.Unleash"] = 1;
    inv.plainCounts["sup.ControlledDestruction"] = 1;

    // 1. CoC 장착 -> 기본 2소켓, 세대 1 공격 칸 연결 거절
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.CastOnCriticalStrike", 2, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(slots[0].gem.socketCount == 2);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 1, {}, "gem.Boneshatter", 2, pack, inv, 1, kAllGen1Ready).ok);

    const auto linkAttempt = GemTransaction::LinkTriggerAttack(slots, 0, 1, pack, 1);
    POE_CHECK(!linkAttempt.ok && slots[0].linkedAttackSlot == -1);
    const auto unlinkAttempt = GemTransaction::LinkTriggerAttack(slots, 0, -1, pack, 1);
    POE_CHECK(!unlinkAttempt.ok && slots[0].linkedAttackSlot == -1);

    // 2. 주문 없이 주문용 보조(Multishot1) 거절(메타 젬에 Spell/Projectile 없음, 실물 미소모)
    const int takesBeforeNoSpell = inv.takeCalls;
    const auto supWithoutSpell = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "sup.Multishot1", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!supWithoutSpell.ok && inv.takeCalls == takesBeforeNoSpell);

    // 3. 메타 안 메타 거절 + 공격 젬(Boneshatter) 담기 거절
    const auto metaInMeta1 = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "gem.CastOnElementalAilment", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!metaInMeta1.ok && metaInMeta1.message.find("메타 젬") != std::string::npos);
    const auto metaInMeta2 = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "gem.CastOnCriticalStrike", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!metaInMeta2.ok);
    const auto attackInMeta = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "gem.Boneshatter", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!attackInMeta.ok);
    POE_CHECK(inv.takeCalls == takesBeforeNoSpell);

    // 4. 일반·추적 주문 젬은 장부 조회나 실물 조작 전에 거절
    const auto plainReject = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, {}, "gem.Spark", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!plainReject.ok && plainReject.message.find("스카이림 원본 주문만") != std::string::npos);
    POE_CHECK(inv.plainCounts.at("gem.Spark") == 2 && inv.takeCalls == takesBeforeNoSpell);

    GemInstance sparkWithSupport;
    sparkWithSupport.instanceId = nextId++;
    sparkWithSupport.gemId = "gem.Spark";
    sparkWithSupport.level = 3;
    sparkWithSupport.socketCount = 2;
    sparkWithSupport.socketedGems.push_back(GemInstance{
        .instanceId = nextId++, .gemId = "sup.Chain1", .level = 1, .socketCount = 0
    });
    const auto trackedKeyWithSup = inv.ReturnGem(sparkWithSupport);
    POE_CHECK(trackedKeyWithSup.has_value());
    const int takesBeforeNested = inv.takeCalls;
    const int returnsBeforeNested = inv.returnCalls;
    const auto trackedReject = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, *trackedKeyWithSup, "gem.Spark", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!trackedReject.ok && trackedReject.message == plainReject.message);
    POE_CHECK(inv.peekCalls == 0 && inv.takeCalls == takesBeforeNested && inv.returnCalls == returnsBeforeNested);
    POE_CHECK(inv.trackedByUid.contains(trackedKeyWithSup->uniqueId));

    // 5. 소켓 4칸에 원본 투사체 주문·범위 주문과 Multishot1·ControlledDestruction을 함께 담는다.
    const std::string projectileId = "spell:Skyrim.esm|01C789";
    const std::string areaId = "spell:Skyrim.esm|012FCC";
    const auto projectileTypes = InferNativeSpellSkillTypes({
        .hasDamage = true, .isProjectile = true, .isRepeatable = true
    });
    const auto areaTypes = InferNativeSpellSkillTypes({
        .hasDamage = true, .isArea = true, .isRepeatable = true
    });
    const NativeSpellTypesLookup lookup = [&](std::string_view bindingId) -> std::optional<std::unordered_set<std::string>> {
        if (bindingId == projectileId) {
            return projectileTypes;
        }
        if (bindingId == areaId) {
            return areaTypes;
        }
        return std::nullopt;
    };
    slots[0].gem.socketCount = 4;
    POE_CHECK(GemTransaction::BindNativeSpellInMeta(slots, nextId, 0, projectileId, projectileTypes, pack, 1, kAllGen1Ready).ok);
    const auto noLookup = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, {}, "sup.Multishot1", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!noLookup.ok && noLookup.message.find("적용 대상 없음") != std::string::npos);
    const NativeSpellTypesLookup unresolved = [](std::string_view) { return std::nullopt; };
    const auto noTypes = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, {}, "sup.Multishot1", 2, pack, inv, 1, kAllGen1Ready, nullptr, unresolved);
    POE_CHECK(!noTypes.ok && noTypes.message == noLookup.message);
    POE_CHECK(inv.takeCalls == takesBeforeNested);
    POE_CHECK(GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, {}, "sup.Multishot1", 2, pack, inv, 1, kAllGen1Ready, nullptr, lookup).ok);
    POE_CHECK(GemTransaction::BindNativeSpellInMeta(slots, nextId, 0, areaId, areaTypes, pack, 1, kAllGen1Ready).ok);

    // 담긴 주문의 자식 소켓 경로(triggeredSpellIndex >= 0)는 세대 1에서 거절
    const int takesBeforeChildPath = inv.takeCalls;
    POE_CHECK(!GemTransaction::SocketSubGem(slots, nextId, 0, 0, {}, "sup.ControlledDestruction", 2, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(!GemTransaction::UnsocketSubGem(slots, 0, 0, 0, inv, 1).ok);
    POE_CHECK(inv.takeCalls == takesBeforeChildPath);

    // 숨은 보조의 addSkillTypes("Triggered") 적용 검증:
    // 원본 주문은 반복 시전이 가능해도 메타 안에서는 SpellEcho와 Unleash가 제외된다.
    for (const std::string_view supportId : { "sup.SpellEcho", "sup.Unleash" }) {
        POE_CHECK(pack.CanSupportApplyToTypes(std::string(supportId), projectileTypes, nullptr, 1));
        const auto rejected = GemTransaction::SocketSubGem(
            slots, nextId, 0, -1, {}, supportId, 2, pack, inv, 1, kAllGen1Ready, nullptr, lookup);
        POE_CHECK(!rejected.ok && rejected.message.find("적용 대상 없음") != std::string::npos);
        POE_CHECK(inv.takeCalls == takesBeforeChildPath);
    }

    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 2, {}, "gem.IceNova", 2, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::SocketSubGem(slots, nextId, 2, -1, {}, "sup.SpellEcho", 2, pack, inv, 1, kAllGen1Ready).ok);

    // ControlledDestruction은 주문 둘 모두에, Multishot1은 투사체 주문에 적용된다.
    POE_CHECK(GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, {}, "sup.ControlledDestruction", 2, pack, inv, 1, kAllGen1Ready, nullptr, lookup).ok);
    const auto multiStatus = GemTransaction::EvaluateMetaSocketSupport(slots[0].gem, 1, pack, 1, lookup);
    POE_CHECK(!multiStatus.appliesToMeta && multiStatus.hasTarget && multiStatus.statusReason.empty());
    POE_CHECK(multiStatus.appliedSpellSocketIndices == (std::vector<std::size_t>{ 0 }));
    const auto ctrlStatus = GemTransaction::EvaluateMetaSocketSupport(slots[0].gem, 3, pack, 1, lookup);
    POE_CHECK(!ctrlStatus.appliesToMeta && ctrlStatus.hasTarget && ctrlStatus.statusReason.empty());
    POE_CHECK(ctrlStatus.appliedSpellSocketIndices == (std::vector<std::size_t>{ 0, 2 }));

    // 6. 투사체 주문을 빼면 Multishot1은 남고 "적용 대상 없음"이 된다.
    const auto unsocket = GemTransaction::UnsocketSubGem(slots, 0, -1, 0, inv, 1);
    POE_CHECK(unsocket.ok && !unsocket.returnedKey && slots[0].gem.socketedGems.size() == 3);
    POE_CHECK(inv.returnCalls == returnsBeforeNested);
    POE_CHECK(slots[0].gem.socketedGems[0].gemId == "sup.Multishot1");
    const auto orphanStatus = GemTransaction::EvaluateMetaSocketSupport(slots[0].gem, 0, pack, 1, lookup);
    POE_CHECK(!orphanStatus.appliesToMeta && orphanStatus.appliedSpellSocketIndices.empty());
    POE_CHECK(!orphanStatus.hasTarget && orphanStatus.statusReason == "적용 대상 없음");
    // ControlledDestruction(인덱스 2)은 남은 범위 주문(인덱스 1)에 적용된다.
    const auto ctrlAfter = GemTransaction::EvaluateMetaSocketSupport(slots[0].gem, 2, pack, 1, lookup);
    POE_CHECK(ctrlAfter.hasTarget && ctrlAfter.appliedSpellSocketIndices == (std::vector<std::size_t>{ 1 }));

    // 7. 메타 젬 자신에 호환되는 보조는 주문 없이도 꽂히고 appliesToMeta == true
    auto coreJson = LoadJsonFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json");
    coreJson["gems"]["sup.RapidCasting1"]["effects"][0]["requireSkillTypes"] = nlohmann::json::array({ "Meta" });
    coreJson["gems"]["sup.RapidCasting1"]["effects"][0]["excludeSkillTypes"] = nlohmann::json::array();
    DataPack metaSupPack;
    POE_CHECK(metaSupPack.LoadFromJsonString(coreJson.dump()));

    auto metaSlots = MakeEmptySlots();
    MockGen1GemInventory metaInv;
    metaInv.plainCounts["gem.CastOnCriticalStrike"] = 1;
    metaInv.plainCounts["sup.RapidCasting1"] = 1;
    POE_CHECK(GemTransaction::EquipSkillGem(metaSlots, nextId, 0, {}, "gem.CastOnCriticalStrike", 2, metaSupPack, metaInv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::SocketSubGem(metaSlots, nextId, 0, -1, {}, "sup.RapidCasting1", 2, metaSupPack, metaInv, 1, kAllGen1Ready).ok);
    const auto selfSupStatus = GemTransaction::EvaluateMetaSocketSupport(metaSlots[0].gem, 0, metaSupPack, 1);
    POE_CHECK(selfSupStatus.appliesToMeta && selfSupStatus.hasTarget && selfSupStatus.statusReason.empty());
}

POE_TEST("P4b-3 native meta binding validates targets and allows duplicate links without inventory calls")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    inv.plainCounts["gem.CastOnCriticalStrike"] = 1;
    inv.plainCounts["gem.CastOnElementalAilment"] = 1;
    inv.plainCounts["gem.Spark"] = 1;
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.CastOnCriticalStrike", 2, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 1, {}, "gem.Spark", 2, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 3, {}, "gem.CastOnElementalAilment", 2, pack, inv, 1, kAllGen1Ready).ok);
    const std::string bindingId = "spell:Skyrim.esm|01C789";
    POE_CHECK(GemTransaction::BindNativeSkill(slots, nextId, 2, bindingId, 2, inv).ok);

    const auto projectileTypes = InferNativeSpellSkillTypes({
        .hasDamage = true, .isProjectile = true, .isRepeatable = true
    });
    const auto channelTypes = InferNativeSpellSkillTypes({ .hasDamage = true });
    const auto firstChildId = nextId;
    const int takesBefore = inv.takeCalls;
    const int returnsBefore = inv.returnCalls;

    POE_CHECK(!GemTransaction::BindNativeSpellInMeta(slots, nextId, 0, bindingId, projectileTypes, pack, 0, kAllGen1Ready).ok);
    POE_CHECK(!GemTransaction::BindNativeSpellInMeta(slots, nextId, 4, bindingId, projectileTypes, pack, 1, kAllGen1Ready).ok);
    // P4b-3에서 두 메타 젬이 ready가 되어, 미준비 거절은 준비 판정을 모두 거짓으로 두고 확인한다.
    const GemReadyCheck noneReady = [](std::string_view) { return false; };
    const auto notReady = GemTransaction::BindNativeSpellInMeta(
        slots, nextId, 0, bindingId, projectileTypes, pack, 1, noneReady);
    POE_CHECK(!notReady.ok && notReady.message == GemForms::UseReasonText(GemForms::GemUseReason::NotReady));
    POE_CHECK(GemForms::ClassifyUse(1, slots[0].gem.gemId).reason == GemForms::GemUseReason::Available);
    POE_CHECK(!GemTransaction::BindNativeSpellInMeta(slots, nextId, 1, bindingId, projectileTypes, pack, 1, kAllGen1Ready).ok);
    POE_CHECK(!GemTransaction::BindNativeSpellInMeta(slots, nextId, 2, bindingId, projectileTypes, pack, 1, kAllGen1Ready).ok);
    const auto malformed = GemTransaction::BindNativeSpellInMeta(
        slots, nextId, 0, "spell:Skyrim.esm|XYZ", projectileTypes, pack, 1, kAllGen1Ready);
    POE_CHECK(!malformed.ok && malformed.message.find("바인딩 키") != std::string::npos);
    POE_CHECK(!GemTransaction::BindNativeSpellInMeta(slots, nextId, 0, bindingId, channelTypes, pack, 1, kAllGen1Ready).ok);
    POE_CHECK(nextId == firstChildId);
    for (const auto& slot : slots) {
        POE_CHECK(slot.gem.socketedGems.empty());
    }

    for (std::uint64_t offset = 0; offset < 2; ++offset) {
        const auto result = GemTransaction::BindNativeSpellInMeta(
            slots, nextId, 0, bindingId, projectileTypes, pack, 1, kAllGen1Ready);
        POE_CHECK(result.ok && !result.returnedKey);
        const auto& child = slots[0].gem.socketedGems.back();
        POE_CHECK(child.instanceId == firstChildId + offset && child.gemId == bindingId);
        POE_CHECK(child.level == 1 && child.quality == 0 && child.xp == 0);
        POE_CHECK(child.socketCount == 0 && child.socketedGems.empty());
    }
    const auto full = GemTransaction::BindNativeSpellInMeta(
        slots, nextId, 0, bindingId, projectileTypes, pack, 1, kAllGen1Ready);
    POE_CHECK(!full.ok && full.message.find("남은 보조 소켓") != std::string::npos);
    POE_CHECK(nextId == firstChildId + 2 && slots[0].gem.socketedGems.size() == 2);
    POE_CHECK(GemTransaction::BindNativeSpellInMeta(slots, nextId, 3, bindingId, projectileTypes, pack, 1, kAllGen1Ready).ok);
    POE_CHECK(slots[2].gem.gemId == bindingId && slots[3].gem.socketedGems.front().gemId == bindingId);
    POE_CHECK(inv.peekCalls == 0 && inv.takeCalls == takesBefore && inv.returnCalls == returnsBefore);
}

POE_TEST("P4b-3 native meta bindings survive equipment returns and are omitted from uninstall returns")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    const std::string metaId = "gem.CastOnCriticalStrike";
    const std::string bindingId = "spell:Skyrim.esm|01C789";
    inv.plainCounts[metaId] = 1;
    inv.plainCounts["gem.Spark"] = 1;
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, metaId, 2, pack, inv, 1, kAllGen1Ready).ok);
    const auto types = InferNativeSpellSkillTypes({ .isProjectile = true, .isRepeatable = true });
    POE_CHECK(GemTransaction::BindNativeSpellInMeta(slots, nextId, 0, bindingId, types, pack, 1, kAllGen1Ready).ok);
    const auto childId = slots[0].gem.socketedGems.front().instanceId;

    const auto unequipped = GemTransaction::UnequipSkillGem(slots, 0, inv);
    POE_CHECK(unequipped.ok && unequipped.returnedKey && !slots[0].occupied && inv.returnCalls == 1);
    const auto& bagMeta = inv.trackedByUid.at(unequipped.returnedKey->uniqueId);
    POE_CHECK(bagMeta.gemId == metaId && bagMeta.socketedGems.size() == 1);
    POE_CHECK(bagMeta.socketedGems.front().gemId == bindingId && bagMeta.socketedGems.front().instanceId == childId);

    POE_CHECK(GemTransaction::EquipSkillGem(
        slots, nextId, 0, *unequipped.returnedKey, metaId, 2, pack, inv, 1, kAllGen1Ready).ok);
    const auto replaced = GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.Spark", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(replaced.ok && replaced.returnedKey && slots[0].gem.gemId == "gem.Spark" && inv.returnCalls == 2);
    const auto& returnedMeta = inv.trackedByUid.at(replaced.returnedKey->uniqueId);
    POE_CHECK(returnedMeta.gemId == metaId && returnedMeta.socketedGems.size() == 1);
    POE_CHECK(returnedMeta.socketedGems.front().gemId == bindingId &&
              returnedMeta.socketedGems.front().instanceId == childId);

    POE_CHECK(GemTransaction::EquipSkillGem(
        slots, nextId, 1, *replaced.returnedKey, metaId, 2, pack, inv, 1, kAllGen1Ready).ok);
    std::vector<std::string> returnedIds;
    GemTransaction::ReturnSlottedGemsForUninstall(slots, [&](const GemInstance& gem) {
        POE_CHECK(gem.socketedGems.empty());
        returnedIds.push_back(gem.gemId);
        return true;
    });
    POE_CHECK(returnedIds == (std::vector<std::string>{ "gem.Spark", metaId }));
    POE_CHECK(!slots[0].occupied && !slots[1].occupied);
}

POE_TEST("P4b-3 uncut gems cannot level native spells in meta sockets")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory gems;
    gems.plainCounts["gem.CastOnCriticalStrike"] = 1;
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.CastOnCriticalStrike", 2, pack, gems, 1, kAllGen1Ready).ok);
    const auto types = InferNativeSpellSkillTypes({ .isRepeatable = true });
    POE_CHECK(GemTransaction::BindNativeSpellInMeta(
        slots, nextId, 0, "spell:Skyrim.esm|01C789", types, pack, 1, kAllGen1Ready).ok);

    FaultInjectableUncutAdapter inv;
    const UncutGemSpec uncut{ UncutGemKind::Skill, 5 };
    inv.uncutCounts[FormatUncutContentId(uncut)] = 1;
    const GemUpgradeTarget target{ .kind = GemUpgradeTargetKind::MetaSocketedGem, .slotIndex = 0, .socketIndex = 0 };
    const auto eligibility = UncutGems::CanLevelUpGem(slots, uncut, target, pack, inv, kAllGen1Ready);
    POE_CHECK(!eligibility.ok && eligibility.message == "스카이림 원본 주문은 레벨이 없습니다.");
    const auto result = UncutGems::LevelUp(slots, nextId, uncut, target, pack, inv, kAllGen1Ready);
    POE_CHECK(!result.ok && result.message == eligibility.message);
    POE_CHECK(inv.CountUncutGem(uncut) == 1 && slots[0].gem.socketedGems.front().level == 1);
}

namespace
{
    // 메타 피커 시험용 원본 주문 서술자(전달 방식·투사체 종류는 ClassifyNativeMetaDelivery가 보는 값)
    NativeSpellDescriptor MakeMetaPickerSpell(std::string bindingId, NativeDelivery delivery,
        NativeProjectileKind projectileKind, bool repeatable = true, bool cloak = false)
    {
        NativeSpellDescriptor desc;
        desc.bindingId = std::move(bindingId);
        desc.displayName = "test";
        desc.hasDamage = true;
        desc.isProjectile = projectileKind == NativeProjectileKind::Missile;
        desc.isRepeatable = repeatable;
        desc.delivery = delivery;
        desc.projectileKind = projectileKind;
        desc.hasCloak = cloak;
        return desc;
    }
}

POE_TEST("P4b-3 meta native spell picker check gives the rejection reason for each blocked spell and slot")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    inv.plainCounts["gem.CastOnCriticalStrike"] = 1;
    inv.plainCounts["gem.Spark"] = 1;
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.CastOnCriticalStrike", 2, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 1, {}, "gem.Spark", 2, pack, inv, 1, kAllGen1Ready).ok);

    const auto aimed = MakeMetaPickerSpell("spell:Skyrim.esm|012FD0", NativeDelivery::Aimed, NativeProjectileKind::Missile);
    const auto selfCast = MakeMetaPickerSpell("spell:Skyrim.esm|01C789", NativeDelivery::Self, NativeProjectileKind::None);
    const auto beam = MakeMetaPickerSpell("spell:Skyrim.esm|02B96C", NativeDelivery::Aimed, NativeProjectileKind::Beam);
    const auto check = [&](std::size_t slot, const NativeSpellDescriptor& desc, std::uint32_t generation = 1,
                           const GemReadyCheck& ready = kAllGen1Ready) {
        return GemTransaction::EvaluateNativeSpellForMetaSlot(slots[slot], desc, pack, generation, ready);
    };

    // 담을 수 있는 갈래: 조준 Missile·Beam, 자기 대상(결정 305)
    for (const auto* desc : { &aimed, &selfCast, &beam }) {
        const auto ok = check(0, *desc);
        POE_CHECK(ok.ok && ok.reason.empty());
    }

    // 칸·세대·메타 젬 쪽 거절
    POE_CHECK(check(0, aimed, 0).reason == "세대 0에서는 메타 젬에 스카이림 원본 주문을 연결할 수 없습니다.");
    POE_CHECK(check(2, aimed).reason == "대상 스킬 칸이 비어 있습니다.");
    POE_CHECK(check(1, aimed).reason == "스카이림 원본 주문을 담을 메타 젬이 필요합니다.");
    const auto unready = check(0, aimed, 1, kNoGen1Ready);
    POE_CHECK(!unready.ok && unready.reason == GemForms::UseReasonText(GemForms::GemUseReason::NotReady));
    POE_CHECK(check(0, aimed, 1, {}).ok);  // 기본 준비 판정: 치명타 시 시전은 이제 ready

    // 주문 쪽 거절: 바인딩 키, 집중 주문, 확인 전 전달 방식(지면 대상·대상 지정·접촉·망토·조준 Lobber)
    const auto malformed = check(0, MakeMetaPickerSpell("spell:Skyrim.esm|XYZ", NativeDelivery::Aimed, NativeProjectileKind::Missile));
    POE_CHECK(!malformed.ok && malformed.reason == "올바르지 않은 스카이림 주문 바인딩 키입니다.");
    const auto channel = check(0, MakeMetaPickerSpell("spell:Skyrim.esm|012FD1", NativeDelivery::Aimed, NativeProjectileKind::Flame, false));
    POE_CHECK(!channel.ok && channel.reason == "집중 주문은 메타 젬에 담을 수 없습니다.");
    const std::string unverifiedReason =
        "땅을 겨누거나 대상을 지정하는 주문, 접촉 주문, 망토 주문은 아직 메타 젬에 담을 수 없습니다.";
    for (const auto& desc : {
             MakeMetaPickerSpell("spell:Skyrim.esm|0A26E1", NativeDelivery::TargetLocation, NativeProjectileKind::Lobber),
             MakeMetaPickerSpell("spell:Skyrim.esm|0A26E2", NativeDelivery::TargetActor, NativeProjectileKind::None),
             MakeMetaPickerSpell("spell:Skyrim.esm|0A26E3", NativeDelivery::Touch, NativeProjectileKind::None),
             MakeMetaPickerSpell("spell:Skyrim.esm|0A26E4", NativeDelivery::Self, NativeProjectileKind::None, true, true),
             MakeMetaPickerSpell("spell:Skyrim.esm|0A26E5", NativeDelivery::Aimed, NativeProjectileKind::Lobber) }) {
        const auto blocked = check(0, desc);
        POE_CHECK(!blocked.ok && blocked.reason == unverifiedReason);
    }

    // 숨은 보조 필터 거절: 시험용으로 숨은 보조가 Projectile을 더 요구하게 바꾼 팩에서 자기 대상 주문
    auto coreJson = LoadJsonFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json");
    coreJson["gems"]["gem.CastOnCriticalStrike"]["effects"][1]["requireSkillTypes"] =
        nlohmann::json::array({ "Spell", "Triggerable", "AND", "Projectile", "AND" });
    DataPack strictPack;
    POE_CHECK(strictPack.LoadFromJsonString(coreJson.dump()));
    const auto filtered = GemTransaction::EvaluateNativeSpellForMetaSlot(slots[0], selfCast, strictPack, 1, kAllGen1Ready);
    POE_CHECK(!filtered.ok && filtered.reason == "이 메타 젬에 담을 수 없는 스카이림 원본 주문입니다.");
    POE_CHECK(GemTransaction::EvaluateNativeSpellForMetaSlot(slots[0], aimed, strictPack, 1, kAllGen1Ready).ok);
}

POE_TEST("P4b-3 meta native spell UI transaction stores the descriptor key and rejects without consuming ids")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    inv.plainCounts["gem.CastOnElementalAilment"] = 1;
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 3, {}, "gem.CastOnElementalAilment", 2, pack, inv, 1, kAllGen1Ready).ok);
    const auto takesBefore = inv.takeCalls;
    const auto returnsBefore = inv.returnCalls;
    const auto firstChildId = nextId;

    const auto rune = MakeMetaPickerSpell("spell:Skyrim.esm|0A26E1", NativeDelivery::TargetLocation, NativeProjectileKind::Lobber);
    const auto runeResult = GemTransaction::BindNativeSpellDescriptorInMeta(slots, nextId, 3, rune, pack, 1, kAllGen1Ready);
    POE_CHECK(!runeResult.ok && runeResult.message.find("아직 메타 젬에 담을 수 없습니다") != std::string::npos);
    const auto outOfRange = GemTransaction::BindNativeSpellDescriptorInMeta(
        slots, nextId, static_cast<std::uint8_t>(kSkillSlotCount), rune, pack, 1, kAllGen1Ready);
    POE_CHECK(!outOfRange.ok && outOfRange.message == "잘못된 스킬 칸 번호입니다.");
    const auto unready = GemTransaction::BindNativeSpellDescriptorInMeta(
        slots, nextId, 3, MakeMetaPickerSpell("spell:Skyrim.esm|012FD0", NativeDelivery::Aimed, NativeProjectileKind::Missile), pack, 1,
        kNoGen1Ready);
    POE_CHECK(!unready.ok && unready.message == GemForms::UseReasonText(GemForms::GemUseReason::NotReady));
    POE_CHECK(nextId == firstChildId && slots[3].gem.socketedGems.empty());

    // 결정 301: 같은 주문을 한 메타에 두 번 담을 수 있고, 소켓이 차면 거래가 거절한다.
    const auto fireBolt = MakeMetaPickerSpell("spell:Skyrim.esm|012FD0", NativeDelivery::Aimed, NativeProjectileKind::Missile);
    for (int i = 0; i < 2; ++i) {
        const auto bound = GemTransaction::BindNativeSpellDescriptorInMeta(slots, nextId, 3, fireBolt, pack, 1, kAllGen1Ready);
        POE_CHECK(bound.ok && !bound.returnedKey);
        POE_CHECK(slots[3].gem.socketedGems.back().gemId == fireBolt.bindingId);
    }
    const auto full = GemTransaction::BindNativeSpellDescriptorInMeta(slots, nextId, 3, fireBolt, pack, 1, kAllGen1Ready);
    POE_CHECK(!full.ok && full.message.find("남은 보조 소켓") != std::string::npos);
    POE_CHECK(nextId == firstChildId + 2);
    POE_CHECK(inv.takeCalls == takesBefore && inv.returnCalls == returnsBefore);

    // 원본 주문 연결 해제는 실물 반환 없이 연결만 푼다(F0).
    const auto unbound = GemTransaction::UnsocketSubGem(slots, 3, -1, 0, inv, 1);
    POE_CHECK(unbound.ok && !unbound.returnedKey && slots[3].gem.socketedGems.size() == 1);
    POE_CHECK(inv.returnCalls == returnsBefore);
}

POE_TEST("P4b-3 meta socket gem candidates show the same reason as the socket transaction")
{
    POE_CHECK(GemTransaction::Gen1MetaChildGemBlockReason(GemKind::Support).empty());
    POE_CHECK(GemTransaction::Gen1MetaChildGemBlockReason(GemKind::Trigger) == "메타 젬 안에는 다른 메타 젬을 장착할 수 없습니다.");
    POE_CHECK(GemTransaction::Gen1MetaChildGemBlockReason(GemKind::Spell) == "메타 젬에는 스카이림 원본 주문만 담을 수 있습니다.");
    POE_CHECK(GemTransaction::Gen1MetaChildGemBlockReason(GemKind::Aura) == "이 메타 젬에 담을 수 없는 스킬 젬입니다.");
    POE_CHECK(GemTransaction::Gen1MetaChildGemBlockReason(GemKind::AttackMelee) == "이 메타 젬에 담을 수 없는 스킬 젬입니다.");

    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    inv.plainCounts["gem.CastOnCriticalStrike"] = 2;
    inv.plainCounts["gem.Spark"] = 1;
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.CastOnCriticalStrike", 2, pack, inv, 1, kAllGen1Ready).ok);
    const auto spark = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "gem.Spark", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!spark.ok && spark.message == GemTransaction::Gen1MetaChildGemBlockReason(GemKind::Spell));
    const auto metaInMeta = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, {}, "gem.CastOnCriticalStrike", 2, pack, inv, 1, kAllGen1Ready);
    POE_CHECK(!metaInMeta.ok && metaInMeta.message == GemTransaction::Gen1MetaChildGemBlockReason(GemKind::Trigger));
    POE_CHECK(inv.plainCounts["gem.Spark"] == 1 && inv.plainCounts["gem.CastOnCriticalStrike"] == 1);
}

POE_TEST("P4b-1 UncutGems: engrave boundaries, not-ready gate, and level-up across all 4 targets")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 100;
    FaultInjectableUncutAdapter inv;

    // 1. 프로덕션 기본(readyOverride 없음): 생산 ready 표(P4b-2: 스킬 젬 Spark·주문 6종)
    inv.uncutCounts["uncut.Skill5"] = 2;
    inv.uncutCounts["uncut.Skill1"] = 2;
    inv.uncutCounts["uncut.Spirit13"] = 1;
    inv.uncutCounts["uncut.Spirit14"] = 2;
    inv.uncutCounts["uncut.Support2"] = 1;

    // 미준비 젬(P4b-5부터 견본은 뼈 박살)은 그 등급의 미가공 스킬 젬으로도 미준비 사유로 거절(등급 초과 아님!)
    const auto* boneshatter = pack.FindGem("gem.Boneshatter", 1);
    POE_CHECK(boneshatter != nullptr && boneshatter->craftingTier >= 1 && boneshatter->craftingTier <= kMaxUncutSkillLevel);
    const auto boneshatterTier = static_cast<std::uint8_t>(boneshatter ? boneshatter->craftingTier : 1);
    inv.uncutCounts.try_emplace(FormatUncutContentId({ UncutGemKind::Skill, boneshatterTier }), 1);
    const auto boneshatterBefore = inv.CountUncutGem({ UncutGemKind::Skill, boneshatterTier });
    const auto notReadyRes = UncutGems::Engrave(nextId, { UncutGemKind::Skill, boneshatterTier }, "gem.Boneshatter", pack, inv);
    POE_CHECK(!notReadyRes.ok && notReadyRes.message == "아직 구현 안 된 젬은 새길 수 없습니다.");
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, boneshatterTier }) == boneshatterBefore);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 2);

    // readyOnly=true 목록: 등급 5 이하의 ready 스킬 젬(Spark 1, Fireball·Frost Darts 3, Frost Bolt·Arc 5, Ice Nova·Cyclone·Lightning Arrow·Poisonburst Arrow 1).
    // Ball Lightning(등급 11)과 미준비 젬은 빠진다.
    POE_CHECK(UncutGems::ListEngravableGems({ UncutGemKind::Skill, 5 }, pack, true) ==
              (std::vector<std::string>{ "gem.Arc", "gem.Cyclone", "gem.Fireball", "gem.FrostBolt", "gem.FrostDarts", "gem.IceNova", "gem.LightningArrow", "gem.PoisonBurstArrow", "gem.Spark", "gem.StormcallerArrow" }));

    // 레벨 1 스킬 새기기 -> 데이터 없는 실물
    const auto engLv1 = UncutGems::Engrave(nextId, { UncutGemKind::Skill, 1 }, "gem.Spark", pack, inv);
    POE_CHECK(engLv1.ok && !engLv1.createdTracked && engLv1.resultingLevel == 1);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 1 }) == 1);
    POE_CHECK(inv.CountPlainGem("gem.Spark") == 1 && inv.trackedByUid.empty());

    // 레벨 5 스킬 새기기 -> 추적 젬(소켓 2칸, 레벨 5)
    const auto engLv5 = UncutGems::Engrave(nextId, { UncutGemKind::Skill, 5 }, "gem.Spark", pack, inv);
    POE_CHECK(engLv5.ok && engLv5.createdTracked && engLv5.resultingLevel == 5 && engLv5.trackedKey.has_value());
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 1);
    const auto createdSpark = inv.FindTrackedGem(*engLv5.trackedKey);
    POE_CHECK(createdSpark && createdSpark->gemId == "gem.Spark" && createdSpark->level == 5 && createdSpark->socketCount == 2);

    // 2. Tier 경계(N-1 거절 vs N 허용), 종류 불일치, 보조·Spirit 새기기(all-ready 정책)
    const auto tierFail = UncutGems::Engrave(nextId, { UncutGemKind::Spirit, 13 }, "gem.Archmage", pack, inv, kAllGen1Ready);
    POE_CHECK(!tierFail.ok && tierFail.message == "미가공 젬의 등급이 모자랍니다.");
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Spirit, 13 }) == 1);

    const auto tierOk = UncutGems::Engrave(nextId, { UncutGemKind::Spirit, 14 }, "gem.Archmage", pack, inv, kAllGen1Ready);
    POE_CHECK(tierOk.ok && tierOk.createdTracked && tierOk.resultingLevel == 14 && tierOk.trackedKey.has_value());
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Spirit, 14 }) == 1);

    // 종류 불일치 거절(사이클론은 Spirit이 아니라 Skill, Archmage는 Skill이 아니라 Spirit)
    POE_CHECK(!UncutGems::Engrave(nextId, { UncutGemKind::Spirit, 14 }, "gem.Cyclone", pack, inv, kAllGen1Ready).ok);
    POE_CHECK(!UncutGems::Engrave(nextId, { UncutGemKind::Skill, 5 }, "gem.HeraldOfIce", pack, inv, kAllGen1Ready).ok);
    POE_CHECK(!UncutGems::Engrave(nextId, { UncutGemKind::Support, 2 }, "gem.Spark", pack, inv, kAllGen1Ready).ok);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Spirit, 14 }) == 1);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 1);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Support, 2 }) == 1);

    // 보조 새기기(SpellEcho Tier 2) -> 데이터 없는 실물, 레벨 1
    const auto supEng = UncutGems::Engrave(nextId, { UncutGemKind::Support, 2 }, "sup.SpellEcho", pack, inv, kAllGen1Ready);
    POE_CHECK(supEng.ok && !supEng.createdTracked && supEng.resultingLevel == 1);
    POE_CHECK(inv.CountPlainGem("sup.SpellEcho") == 1 && inv.CountUncutGem({ UncutGemKind::Support, 2 }) == 0);

    // 3. 레벨 올리기 대상 4종 + Tier 무시 + 거절 사례
    inv.uncutCounts["uncut.Skill8"] = 3;
    inv.uncutCounts["uncut.Skill20"] = 2;
    inv.uncutCounts["uncut.Spirit4"] = 2;
    inv.uncutCounts["uncut.Support3"] = 1;
    inv.plainGemCounts["gem.Spark"] = 3;  // 더미 3개

    // (a) 칸의 젬(Tier 14 CoC 레벨 1 -> 미가공 Spirit 4로 레벨 4: Tier를 보지 않음!)
    slots[0].occupied = true;
    slots[0].gem = GemInstance{ .instanceId = nextId++, .gemId = "gem.CastOnCriticalStrike", .level = 1, .socketCount = 2 };
    slots[0].gem.socketedGems.push_back(GemInstance{ .instanceId = nextId++, .gemId = "gem.Spark", .level = 1, .socketCount = 2 });
    slots[0].gem.socketedGems.push_back(GemInstance{ .instanceId = nextId++, .gemId = "sup.Multishot1", .level = 1, .socketCount = 0 });

    const auto upSlot = UncutGems::LevelUp(
        slots, nextId, { UncutGemKind::Spirit, 4 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::SlottedGem, .slotIndex = 0 },
        pack, inv, kAllGen1Ready);
    POE_CHECK(upSlot.ok && slots[0].gem.level == 4 && slots[0].gem.xp == 0);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Spirit, 4 }) == 1);

    // 같거나 낮은 레벨 거절 + 미소모
    const auto sameLv = UncutGems::LevelUp(
        slots, nextId, { UncutGemKind::Spirit, 4 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::SlottedGem, .slotIndex = 0 },
        pack, inv, kAllGen1Ready);
    POE_CHECK(!sameLv.ok && inv.CountUncutGem({ UncutGemKind::Spirit, 4 }) == 1);

    // (b) 칸의 메타 젬에 담긴 주문(Spark 레벨 1 -> 20, 요구 미달이어도 허용)
    const auto upMetaSpell = UncutGems::LevelUp(
        slots, nextId, { UncutGemKind::Skill, 20 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::MetaSocketedGem, .slotIndex = 0, .socketIndex = 0 },
        pack, inv, kAllGen1Ready);
    POE_CHECK(upMetaSpell.ok && slots[0].gem.socketedGems[0].level == 20 && slots[0].gem.socketedGems[0].xp == 0);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 20 }) == 1);

    // 메타 젬 소켓의 보조 대상 거절
    const auto upMetaSup = UncutGems::LevelUp(
        slots, nextId, { UncutGemKind::Skill, 20 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::MetaSocketedGem, .slotIndex = 0, .socketIndex = 1 },
        pack, inv, kAllGen1Ready);
    POE_CHECK(!upMetaSup.ok && inv.CountUncutGem({ UncutGemKind::Skill, 20 }) == 1);

    // 미가공 보조 젬으로 레벨 올리기 거절
    const auto upWithSupUncut = UncutGems::LevelUp(
        slots, nextId, { UncutGemKind::Support, 3 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::SlottedGem, .slotIndex = 0 },
        pack, inv, kAllGen1Ready);
    POE_CHECK(!upWithSupUncut.ok && inv.CountUncutGem({ UncutGemKind::Support, 3 }) == 1);

    // (c) 가방의 추적 젬(실물을 움직이지 않고 장부 레벨만 변경: removePlain/addPlain/addTracked 호출 0)
    const int rmBefore = inv.removePlainCalls;
    const int addPlainBefore = inv.addPlainCalls;
    const int addTrackedBefore = inv.addTrackedCalls;
    const auto upTracked = UncutGems::LevelUp(
        slots, nextId, { UncutGemKind::Skill, 8 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::TrackedBagGem, .itemKey = *engLv5.trackedKey },
        pack, inv);
    POE_CHECK(upTracked.ok && upTracked.resultingLevel == 8);
    POE_CHECK(inv.removePlainCalls == rmBefore && inv.addPlainCalls == addPlainBefore && inv.addTrackedCalls == addTrackedBefore);
    POE_CHECK(inv.FindTrackedGem(*engLv5.trackedKey)->level == 8);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 8 }) == 2);

    // (d) 가방의 레벨 1 데이터 없는 젬 더미(3개 중 1개만 추적 젬으로, 나머지 2개는 그대로)
    const auto upPlain = UncutGems::LevelUp(
        slots, nextId, { UncutGemKind::Skill, 8 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::PlainBagGem, .gemId = "gem.Spark" },
        pack, inv);
    POE_CHECK(upPlain.ok && upPlain.createdTracked && upPlain.trackedKey.has_value() && upPlain.resultingLevel == 8);
    POE_CHECK(inv.CountPlainGem("gem.Spark") == 2);
    const auto upgradedPlain = inv.FindTrackedGem(*upPlain.trackedKey);
    POE_CHECK(upgradedPlain && upgradedPlain->gemId == "gem.Spark" && upgradedPlain->level == 8 && upgradedPlain->socketCount == 2);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 8 }) == 1);

    // 대상 없음 거절(빈 칸, 존재하지 않는 키, 가방에 없는 일반 젬)
    POE_CHECK(!UncutGems::LevelUp(slots, nextId, { UncutGemKind::Skill, 8 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::SlottedGem, .slotIndex = 5 }, pack, inv).ok);
    POE_CHECK(!UncutGems::LevelUp(slots, nextId, { UncutGemKind::Skill, 8 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::TrackedBagGem, .itemKey = InventoryItemKey{ 0x14, 0xFFFF } }, pack, inv).ok);
    POE_CHECK(!UncutGems::LevelUp(slots, nextId, { UncutGemKind::Skill, 8 },
        GemUpgradeTarget{ .kind = GemUpgradeTargetKind::PlainBagGem, .gemId = "gem.Fireball" }, pack, inv, kAllGen1Ready).ok);
    POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 8 }) == 1);
}

POE_TEST("P4b-1 UncutGems fault injection guarantees zero duplication and records rollback diagnostics")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 500;

    // 1. 미가공 젬이 줄지 않음(RemoveUncutGem 실패) -> 아무것도 안 바뀜
    {
        FaultInjectableUncutAdapter inv;
        inv.uncutCounts["uncut.Skill5"] = 2;
        inv.plainGemCounts["gem.Spark"] = 1;
        inv.failRemoveUncut = true;

        const auto eng = UncutGems::Engrave(nextId, { UncutGemKind::Skill, 5 }, "gem.Spark", pack, inv);
        POE_CHECK(!eng.ok && !eng.diagnostics.rollbackAttempted);
        POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 2);
        POE_CHECK(inv.CountGemForm("gem.Spark") == 1 && inv.trackedByUid.empty());

        slots[0].occupied = true;
        slots[0].gem = GemInstance{ .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 2 };
        const auto up = UncutGems::LevelUp(
            slots, nextId, { UncutGemKind::Skill, 5 },
            GemUpgradeTarget{ .kind = GemUpgradeTargetKind::SlottedGem, .slotIndex = 0 },
            pack, inv);
        POE_CHECK(!up.ok && slots[0].gem.level == 1 && inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 2);
    }

    // 2. 넣기 실패(수량 불변) -> 꺼낸 것과 미가공 젬 모두 되돌려짐(복제 0)
    {
        FaultInjectableUncutAdapter inv;
        inv.uncutCounts["uncut.Skill5"] = 2;
        inv.plainGemCounts["gem.Spark"] = 3;
        inv.failAddTrackedNoItem = true;

        // 새기기 넣기 실패 -> 미가공 젬 환급
        const auto eng = UncutGems::Engrave(nextId, { UncutGemKind::Skill, 5 }, "gem.Spark", pack, inv);
        POE_CHECK(!eng.ok && eng.diagnostics.rollbackAttempted && !eng.diagnostics.rollbackFailed && eng.diagnostics.uncutRefunded);
        POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 2);
        POE_CHECK(inv.CountGemForm("gem.Spark") == 3 && inv.trackedByUid.empty());

        // 가방 레벨 1 올리기 넣기 실패 -> 꺼낸 레벨 1 젬 + 미가공 젬 모두 환급
        const auto up = UncutGems::LevelUp(
            slots, nextId, { UncutGemKind::Skill, 5 },
            GemUpgradeTarget{ .kind = GemUpgradeTargetKind::PlainBagGem, .gemId = "gem.Spark" },
            pack, inv);
        POE_CHECK(!up.ok && up.diagnostics.rollbackAttempted && !up.diagnostics.rollbackFailed && up.diagnostics.uncutRefunded);
        POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 2);
        POE_CHECK(inv.CountPlainGem("gem.Spark") == 3 && inv.CountGemForm("gem.Spark") == 3 && inv.trackedByUid.empty());
    }

    // 3. 수량은 늘었는데 장부 번호 없음 -> 넣은 실물 다시 꺼내 감소 확인 뒤 미가공 젬 돌려줌(복제 0)
    {
        FaultInjectableUncutAdapter inv;
        inv.uncutCounts["uncut.Skill5"] = 2;
        inv.plainGemCounts["gem.Spark"] = 2;
        inv.failAddTrackedMissingLedger = true;

        const auto eng = UncutGems::Engrave(nextId, { UncutGemKind::Skill, 5 }, "gem.Spark", pack, inv);
        POE_CHECK(!eng.ok && eng.diagnostics.rollbackAttempted && !eng.diagnostics.rollbackFailed && eng.diagnostics.uncutRefunded);
        POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 2);
        POE_CHECK(inv.CountGemForm("gem.Spark") == 2 && inv.CountPlainGem("gem.Spark") == 2 && inv.trackedByUid.empty());

        const auto up = UncutGems::LevelUp(
            slots, nextId, { UncutGemKind::Skill, 5 },
            GemUpgradeTarget{ .kind = GemUpgradeTargetKind::PlainBagGem, .gemId = "gem.Spark" },
            pack, inv);
        POE_CHECK(!up.ok && up.diagnostics.rollbackAttempted && !up.diagnostics.rollbackFailed && up.diagnostics.uncutRefunded);
        POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 2);
        POE_CHECK(inv.CountGemForm("gem.Spark") == 2 && inv.CountPlainGem("gem.Spark") == 2 && inv.trackedByUid.empty());
    }

    // 4. 수량은 늘었는데 번호 없음 + 다시 꺼내기 실패 -> 미가공 젬을 돌려주지 않음(복제보다 레벨 손실!)
    {
        FaultInjectableUncutAdapter inv;
        inv.uncutCounts["uncut.Skill5"] = 2;
        inv.plainGemCounts["gem.Spark"] = 1;
        inv.failAddTrackedMissingLedger = true;
        inv.failRemovePlain = true;

        const auto eng = UncutGems::Engrave(nextId, { UncutGemKind::Skill, 5 }, "gem.Spark", pack, inv);
        POE_CHECK(!eng.ok && eng.diagnostics.rollbackAttempted && eng.diagnostics.rollbackFailed && !eng.diagnostics.uncutRefunded);
        POE_CHECK(inv.CountUncutGem({ UncutGemKind::Skill, 5 }) == 1);  // 미가공 젬 소모 유지(복제 방지)
        POE_CHECK(inv.CountGemForm("gem.Spark") == 2 && inv.trackedByUid.empty());
        POE_CHECK(!eng.diagnostics.detail.empty());
        POE_CHECK(eng.diagnostics.detail.find("uncut.Skill5") != std::string::npos);
        POE_CHECK(eng.diagnostics.detail.find("gem.Spark") != std::string::npos);

        // PlainBagGem: 첫 번째 RemovePlainGem(대상 꺼내기)은 성공, 두 번째 RemovePlainGem(번호 없는 실물 회수)은 실패
        FaultInjectableUncutAdapter inv2;
        inv2.uncutCounts["uncut.Skill5"] = 2;
        inv2.plainGemCounts["gem.Spark"] = 2;
        inv2.failAddTrackedMissingLedger = true;
        inv2.failRemovePlainOnCall = 2;

        const auto up = UncutGems::LevelUp(
            slots, nextId, { UncutGemKind::Skill, 5 },
            GemUpgradeTarget{ .kind = GemUpgradeTargetKind::PlainBagGem, .gemId = "gem.Spark" },
            pack, inv2);
        POE_CHECK(!up.ok && up.diagnostics.rollbackAttempted && up.diagnostics.rollbackFailed && !up.diagnostics.uncutRefunded);
        POE_CHECK(inv2.CountUncutGem({ UncutGemKind::Skill, 5 }) == 1);  // 미가공 젬 미환급(복제 방지)
        POE_CHECK(inv2.CountGemForm("gem.Spark") == 2 && inv2.trackedByUid.empty());
        POE_CHECK(up.diagnostics.detail.find("uncut.Skill5") != std::string::npos);
        POE_CHECK(up.diagnostics.detail.find("gem.Spark") != std::string::npos);
    }

    // 5. 되돌리기 자체 실패 -> 진단에 폼별 수량 기록
    {
        FaultInjectableUncutAdapter inv;
        inv.uncutCounts["uncut.Skill5"] = 2;
        inv.plainGemCounts["gem.Spark"] = 2;
        inv.failAddTrackedNoItem = true;
        inv.failAddUncut = true;

        const auto eng = UncutGems::Engrave(nextId, { UncutGemKind::Skill, 5 }, "gem.Spark", pack, inv);
        POE_CHECK(!eng.ok && eng.diagnostics.rollbackAttempted && eng.diagnostics.rollbackFailed && !eng.diagnostics.uncutRefunded);
        POE_CHECK(eng.diagnostics.uncutBefore == 2 && eng.diagnostics.uncutAfter == 1);
        POE_CHECK(eng.diagnostics.targetFormBefore == 2 && eng.diagnostics.targetFormAfter == 2);
        POE_CHECK(eng.diagnostics.detail.find("uncut.Skill5") != std::string::npos);
        POE_CHECK(eng.diagnostics.detail.find("gem.Spark") != std::string::npos);

        // PlainBagGem: 넣기 실패 + 레벨 1 젬 복구도 실패
        inv.failAddPlain = true;
        const auto up = UncutGems::LevelUp(
            slots, nextId, { UncutGemKind::Skill, 5 },
            GemUpgradeTarget{ .kind = GemUpgradeTargetKind::PlainBagGem, .gemId = "gem.Spark" },
            pack, inv);
        POE_CHECK(!up.ok && up.diagnostics.rollbackAttempted && up.diagnostics.rollbackFailed && !up.diagnostics.uncutRefunded);
        POE_CHECK(up.diagnostics.uncutBefore == 1 && up.diagnostics.uncutAfter == 0);
        POE_CHECK(up.diagnostics.targetFormBefore == 2 && up.diagnostics.targetFormAfter == 1);
        POE_CHECK(up.diagnostics.detail.find("uncut.Skill5") != std::string::npos);
        POE_CHECK(up.diagnostics.detail.find("gem.Spark") != std::string::npos);

        // TrackedBagGem: 장부 갱신 실패 + 미가공 젬 환급 실패
        FaultInjectableUncutAdapter inv3;
        inv3.uncutCounts["uncut.Skill5"] = 1;
        inv3.trackedByUid[0x6001] = GemInstance{ .instanceId = 99, .gemId = "gem.Spark", .level = 2, .socketCount = 2 };
        inv3.failSetTrackedLevel = true;
        inv3.failAddUncut = true;
        const auto upTrackedFail = UncutGems::LevelUp(
            slots, nextId, { UncutGemKind::Skill, 5 },
            GemUpgradeTarget{ .kind = GemUpgradeTargetKind::TrackedBagGem, .itemKey = InventoryItemKey{ 0x14, 0x6001 } },
            pack, inv3);
        POE_CHECK(!upTrackedFail.ok && upTrackedFail.diagnostics.rollbackAttempted && upTrackedFail.diagnostics.rollbackFailed);
        POE_CHECK(inv3.trackedByUid[0x6001].level == 2);
        POE_CHECK(upTrackedFail.diagnostics.detail.find("uncut.Skill5") != std::string::npos);
    }
}

POE_TEST("P4b-1 independent kGen1StarterExpectations matches production GemForms::ReadyStarterContent(1)")
{
    // 실제 독립 기대표와 생산 표 대조: ready가 늘었는데 kGen1StarterExpectations를 고치지 않으면 실패한다.
    const auto actualCheck = VerifyGen1StarterExpectationsMatch(
        kGen1StarterExpectations, GemForms::ReadyStarterContent(1));
    POE_CHECK(actualCheck.ok);

    // 음성 대조: 생산 표에 ready 젬이 하나 늘었는데(가상의 뼈 박살) 기대표는 그대로일 때 실패
    std::vector<GemForms::StarterContentItem> expandedReady;
    for (const auto& item : kGen1StarterExpectations) {
        expandedReady.push_back({ item.contentId, item.localFormId });
    }
    expandedReady.push_back({ "gem.Boneshatter", 0x0008C3u });
    const auto mismatchCount = VerifyGen1StarterExpectationsMatch(kGen1StarterExpectations, expandedReady);
    POE_CHECK(!mismatchCount.ok && !mismatchCount.detail.empty());

    // 음성 대조: 폼 ID가 다를 때 실패
    const std::array<GemForms::StarterContentItem, 1> wrongForm{{
        { "gem.Spark", 0x000999u }
    }};
    const auto mismatchForm = VerifyGen1StarterExpectationsMatch(kGen1StarterExpectations, wrongForm);
    POE_CHECK(!mismatchForm.ok && !mismatchForm.detail.empty());
}

POE_TEST("P4b-1 UncutFormTables matches AllUncutGemSpecs one-to-one, round-trips lookups, and stays disjoint from GemForms")
{
    const auto& specs = AllUncutGemSpecs();
    const auto& forms = UncutForms::kForms;
    POE_CHECK(forms.size() == specs.size());

    std::set<std::uint32_t> gemFormIds;
    for (const auto& gem : GemForms::kPhysicalForms) {
        gemFormIds.insert(gem.localFormId);
    }

    std::set<std::uint32_t> seenFormIds;
    std::set<std::pair<UncutGemKind, std::uint8_t>> seenSpecs;
    std::uint32_t prevFormId = 0;
    for (const auto& row : forms) {
        POE_CHECK(row.localFormId > prevFormId);
        prevFormId = row.localFormId;
        POE_CHECK(seenFormIds.insert(row.localFormId).second);
        POE_CHECK(!gemFormIds.contains(row.localFormId));
        POE_CHECK(GemForms::FindPhysical(row.localFormId) == nullptr);

        const auto parsed = ParseUncutContentId(row.contentId);
        POE_CHECK(parsed.has_value());
        if (!parsed) {
            continue;
        }
        POE_CHECK(FormatUncutContentId(*parsed) == row.contentId);
        POE_CHECK(seenSpecs.insert({ parsed->kind, parsed->level }).second);

        const auto lookedUpFormId = UncutGemLocalFormId(*parsed);
        POE_CHECK(lookedUpFormId.has_value() && *lookedUpFormId == row.localFormId);
        const auto lookedUpSpec = UncutGemSpecFromLocalFormId(row.localFormId);
        POE_CHECK(lookedUpSpec.has_value() && *lookedUpSpec == *parsed);
    }
    POE_CHECK(seenFormIds.size() == specs.size());
    POE_CHECK(seenSpecs.size() == specs.size());

    for (const auto& spec : specs) {
        POE_CHECK(seenSpecs.contains({ spec.kind, spec.level }));
        const auto formId = UncutGemLocalFormId(spec);
        POE_CHECK(formId.has_value());
        if (formId) {
            const auto roundTrip = UncutGemSpecFromLocalFormId(*formId);
            POE_CHECK(roundTrip.has_value() && *roundTrip == spec);
        }
    }

    for (const UncutGemSpec invalidSpec : {
             UncutGemSpec{ UncutGemKind::Skill, 0 },
             UncutGemSpec{ UncutGemKind::Skill, 21 },
             UncutGemSpec{ UncutGemKind::Support, 0 },
             UncutGemSpec{ UncutGemKind::Support, 6 },
             UncutGemSpec{ UncutGemKind::Spirit, 0 },
             UncutGemSpec{ UncutGemKind::Spirit, 3 },
             UncutGemSpec{ UncutGemKind::Spirit, 21 },
         }) {
        POE_CHECK(!UncutGemLocalFormId(invalidSpec).has_value());
    }

    for (const std::uint32_t nonUncutFormId : { 0u, 0x000880u, 0x0008E2u, 0x00090Du }) {
        POE_CHECK(!UncutGemSpecFromLocalFormId(nonUncutFormId).has_value());
    }
}

POE_TEST("Decision 308: support slot checks for the picker match SocketSubGem results and ignore capacity on request")
{
    const DataPack pack = LoadGen1Pack();
    auto slots = MakeEmptySlots();
    std::uint64_t nextId = 1;
    MockGen1GemInventory inv;
    for (const char* id : { "gem.Spark", "gem.Fireball", "gem.HeraldOfIce" }) {
        inv.plainCounts[id] = 1;
    }
    const std::vector<std::string> supports = { "sup.Multishot1", "sup.Chain1", "sup.Pierce1", "sup.DeadlyHerald" };
    for (const auto& id : supports) {
        inv.plainCounts[id] = 4;
    }
    constexpr std::uint8_t sockets = GemTransaction::DefaultStarterSockets(1, 3);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.Spark", sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 1, {}, "gem.Fireball", sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 2, {}, "gem.HeraldOfIce", sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "sup.Multishot1", sockets, pack, inv, 1, kAllGen1Ready).ok);

    // 칸·보조 조합마다 판정(용량 포함)과 실제 거래 결과가 같다. 거래는 복사본에서 한다.
    int compared = 0;
    int rejected = 0;
    for (std::uint8_t slot = 0; slot < 3; ++slot) {
        for (const auto& id : supports) {
            const auto check = GemTransaction::EvaluateSupportForSlot(slots[slot], id, pack, 1, true, kAllGen1Ready);
            auto copy = slots;
            auto copyId = nextId;
            auto copyInv = inv;
            const auto tx = GemTransaction::SocketSubGem(copy, copyId, slot, -1, {}, id, sockets, pack, copyInv, 1, kAllGen1Ready);
            POE_CHECK(check.ok == tx.ok);
            if (!check.ok) {
                POE_CHECK(check.reason == tx.message);
                ++rejected;
            }
            ++compared;
        }
    }
    POE_CHECK(compared == 12);
    POE_CHECK(rejected > 0);  // 같은 계열 중복이나 호환되지 않는 조합이 하나 이상 있어야 판정을 본 것이다

    const auto dup = GemTransaction::EvaluateSupportForSlot(slots[0], "sup.Multishot1", pack, 1, false, kAllGen1Ready);
    POE_CHECK(!dup.ok && dup.reason.find("같은 계열") != std::string::npos);

    // 소켓을 다 채운 칸: 용량을 보면 거절, 보지 않으면(선택 창) 호환 판정만 한다.
    POE_CHECK(GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, "sup.Pierce1", sockets, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(slots[0].gem.socketedGems.size() == slots[0].gem.socketCount);
    const auto full = GemTransaction::EvaluateSupportForSlot(slots[0], "sup.Chain1", pack, 1, true, kAllGen1Ready);
    POE_CHECK(!full.ok && full.reason.find("남은 보조 소켓") != std::string::npos);
    const auto ignoreFull = GemTransaction::EvaluateSupportForSlot(slots[0], "sup.Chain1", pack, 1, false, kAllGen1Ready);
    const auto chainOnFireball = GemTransaction::EvaluateSupportForSlot(slots[1], "sup.Chain1", pack, 1, false, kAllGen1Ready);
    POE_CHECK(ignoreFull.reason.find("남은 보조 소켓") == std::string::npos);
    POE_CHECK(chainOnFireball.ok);

    // 빈 칸과 세대 0은 거절한다.
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(slots[5], "sup.Chain1", pack, 1, false, kAllGen1Ready).ok);
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(slots[1], "sup.Chain1", pack, 0, false, kAllGen1Ready).ok);
}

// Compare primary skill/support type expressions in memory. This does not certify
// delivery, sockets, granted skills, additional effects or a playable 1.0 pack.
int CompareClientSupportTypes(const std::filesystem::path& source)
{
    using nlohmann::json;
    const auto report = LoadJsonFile(source);
    POE_CHECK(report.at("schema") == "skyrimpoe.clientGemReview");
    POE_CHECK(report.at("clientTag") == "poe2_production/tags/" + std::string(kClientDataVersion));
    POE_CHECK(report.at("playable") == false);
    const auto& catalog = report.at("gems");
    const auto original = LoadGen1Pack();
    auto trial = LoadJsonFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json");
    auto& gems = trial.at("gems");
    POE_CHECK(gems.size() == catalog.size());
    std::vector<std::string> supports, actives;
    for (auto& [id, gem] : gems.items()) {
        const auto& row = catalog.at(id);
        const auto& previous = row.at("playableIdentity");
        for (const auto* field : {"gameId", "variantId", "grantedEffectId"})
            POE_CHECK(previous.at(field) == gem.at("source").at(field));
        const auto& effect = row.at("effects").at(row.at("clientIdentity").at("grantedEffectId").get<std::string>());
        auto& primary = gem.at("effects").at(0);
        POE_CHECK(primary.at("support") == effect.at("isSupport"));
        if (effect.at("isSupport").get<bool>()) {
            supports.push_back(id);
            primary.at("requireSkillTypes") = effect.at("allowedSkillTypes");
            primary.at("excludeSkillTypes") = effect.at("excludedSkillTypes");
        } else {
            actives.push_back(id);
            primary.at("skillTypes") = effect.at("activeSkill").at("skillTypes");
        }
    }
    DataPack candidate;
    std::string error;
    if (!candidate.LoadFromJsonString(trial.dump(), &error)) throw std::runtime_error(error);
    json result = {{"playable", false}, {"pairs", supports.size() * actives.size()},
                   {"added", json::array()}, {"removed", json::array()}};
    for (const auto& support : supports) {
        for (const auto& active : actives) {
            const bool before = original.CanSupportApply(support, active, nullptr, 1);
            const bool after = candidate.CanSupportApply(support, active, nullptr, 1);
            if (before != after) result[after ? "added" : "removed"].push_back({support, active});
        }
    }
    std::cout << result.dump() << "\n";
    return 0;
}


void CheckTrialPenetrationSockets(const DataPack& pack)
{
    auto slots = MakeEmptySlots();
    std::uint64_t next = 1;
    MockGen1GemInventory inv;
    inv.plainCounts["gem.Fireball"] = 1;
    inv.plainCounts["gem.Spark"] = 1;
    for (const auto key : {"sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration"}) {
        inv.plainCounts[key] = 1;
    }
    POE_CHECK(GemTransaction::EquipSkillGem(slots, next, 0, {}, "gem.Fireball", 2, pack, inv, 1, kAllGen1Ready).ok);
    POE_CHECK(GemTransaction::EquipSkillGem(slots, next, 1, {}, "gem.Spark", 2, pack, inv, 1, kAllGen1Ready).ok);
    const auto socket = [&](std::uint8_t index, const char* id) {
        return GemTransaction::SocketSubGem(slots, next, index, -1, {}, id, 2, pack, inv, 1, kAllGen1Ready);
    };
    POE_CHECK(socket(0, "sup.FirePenetration1").ok);
    const auto calls = inv.takeCalls;
    POE_CHECK(!socket(0, "sup.ColdPenetration").ok);
    POE_CHECK(!socket(0, "sup.LightningPenetration").ok);
    POE_CHECK(calls == inv.takeCalls && slots[0].gem.socketedGems.size() == 1);
    POE_CHECK(socket(1, "sup.ColdPenetration").ok);
}

POE_TEST("1.0 infusions expire independently and pay separately for each skill occurrence")
{
    using Kind = InfusionKind;
    constexpr std::array kinds{Kind::Fire, Kind::Cold, Kind::Lightning, Kind::Verisium};
    const auto never = [] { return 99.9; };
    ElementalInfusions state;
    InfusionRules rules;
    for (unsigned i = 0; i < 3; ++i) {
        for (const auto kind : kinds) POE_CHECK(state.Grant(kind, i, rules));
    }
    for (const auto kind : kinds) POE_CHECK(!state.Grant(kind, 3.0, rules));
    // 냉기 최대치만 늘리면 냉기와 베리시움(원소 최대치 중 가장 큰 값)만 하나 더 받는다.
    rules.additionalMaximum = {0, 1, 0};
    POE_CHECK(!state.Grant(Kind::Fire, 4.0, rules) && !state.Grant(Kind::Lightning, 4.0, rules));
    POE_CHECK(state.Grant(Kind::Cold, 4.0, rules) && state.Grant(Kind::Verisium, 4.0, rules));
    for (const auto kind : {Kind::Fire, Kind::Lightning}) POE_CHECK(state.Count(kind, 21.0, rules) == 1);
    for (const auto kind : {Kind::Cold, Kind::Verisium}) POE_CHECK(state.Count(kind, 21.0, rules) == 2);

    // 같은 종류를 먼저 쓰고, 없을 때만 베리시움으로 대신한다. 부를 때마다 하나씩 낸다.
    POE_CHECK(state.Consume(Kind::Fire, 21.0, rules, never) == Kind::Fire);
    POE_CHECK(state.Consume(Kind::Fire, 21.0, rules, never) == Kind::Verisium);
    POE_CHECK(state.Consume(Kind::Cold, 21.0, rules, never) == Kind::Cold);
    POE_CHECK(state.Count(Kind::Verisium, 21.0, rules) == 1);
    POE_CHECK(state.Holds(Kind::Fire, 21.0, rules) && state.Count(Kind::Verisium, 21.0, rules) == 1);  // 베리시움이 대신한다
    POE_CHECK(state.Consume(Kind::Fire, 21.0, rules, never) == Kind::Verisium);
    // Holds는 Consume이 낼 것이 있는지를 쓰지 않고 답한다.
    POE_CHECK(!state.Holds(Kind::Fire, 21.0, rules));
    POE_CHECK(state.Holds(Kind::Cold, 21.0, rules) && !state.Holds(Kind::Cold, 30.0, rules));
    POE_CHECK(!state.Consume(Kind::Fire, 21.0, rules, never));

    // 최대치가 줄면 먼저 끝날 주입부터 잃는다.
    state.Reset();
    for (unsigned i = 0; i < 4; ++i) POE_CHECK(state.Grant(Kind::Cold, 44.0 + i, rules));
    rules.additionalMaximum = {};
    POE_CHECK(state.Count(Kind::Cold, 48.0, rules) == 3 && state.Count(Kind::Cold, 64.5, rules) == 3);
    POE_CHECK(state.Count(Kind::Cold, 65.5, rules) == 2);
    state.Reset();
    for (const auto kind : kinds) POE_CHECK(state.Count(kind, 0.0, rules) == 0);
}

POE_TEST("1.0 infusion passives: longer duration, kept, duplicated and different infusions")
{
    using Kind = InfusionKind;
    const auto always = [] { return 0.0; };
    const auto never = [] { return 99.9; };
    ElementalInfusions state;
    InfusionRules rules;
    rules.durationIncPct = 50.0;
    POE_CHECK(state.Grant(Kind::Fire, 0.0, rules));
    POE_CHECK(state.Count(Kind::Fire, 29.9, rules) == 1 && state.Count(Kind::Fire, 30.0, rules) == 0);

    // 남길 확률이 맞으면 소모한 것으로 치면서 주입은 그대로다.
    rules = {};
    rules.keepChancePct = 10.0;
    POE_CHECK(state.Grant(Kind::Cold, 30.0, rules));
    POE_CHECK(state.Consume(Kind::Cold, 30.0, rules, always) == Kind::Cold && state.Count(Kind::Cold, 30.0, rules) == 1);
    POE_CHECK(state.Consume(Kind::Cold, 30.0, rules, never) == Kind::Cold && state.Count(Kind::Cold, 30.0, rules) == 0);

    rules = {};
    rules.duplicateChancePct = 5.0;
    POE_CHECK(state.Collect(Kind::Cold, 30.0, rules, never) && state.Count(Kind::Cold, 30.0, rules) == 1);
    POE_CHECK(state.Collect(Kind::Cold, 30.0, rules, always) && state.Count(Kind::Cold, 30.0, rules) == 3);
    POE_CHECK(!state.Collect(Kind::Cold, 30.0, rules, always));

    // 주운 종류는 하나만 늘고, 다른 원소 하나가 더 생긴다.
    for (const auto roll : {0.0, 99.9}) {
        state.Reset();
        rules = {};
        rules.gainsDifferentKind = true;
        POE_CHECK(state.Collect(Kind::Lightning, 30.0, rules, [roll] { return roll; }));
        POE_CHECK(state.Count(Kind::Lightning, 30.0, rules) == 1 && state.Count(Kind::Verisium, 30.0, rules) == 0);
        POE_CHECK(state.Count(Kind::Fire, 30.0, rules) + state.Count(Kind::Cold, 30.0, rules) == 1);
    }

    // 원소 평형: 화염 → 번개 → 냉기 → 화염. 세 종류가 한 바퀴 돌고 베리시움은 그대로다.
    POE_CHECK(rules.RemnantFor(Kind::Fire) == Kind::Fire);
    rules.equilibrium = true;
    POE_CHECK(rules.RemnantFor(Kind::Fire) == Kind::Lightning && rules.RemnantFor(Kind::Lightning) == Kind::Cold);
    POE_CHECK(rules.RemnantFor(Kind::Cold) == Kind::Fire && rules.RemnantFor(Kind::Verisium) == Kind::Verisium);
}

// Run against the generated client bundle and the final packaged pack, never the 0.5 fixture.
void CheckDevGemFlow(const DataPack& pack, const SaveGeneration& dev)
{
    using namespace SkyrimPoE::Core::SaveRecord;
    struct Row { const char* id; UncutGemKind kind; std::uint8_t tier; std::uint32_t form; };
    constexpr Row rows[] = {
        { "gem.FreezingMark", UncutGemKind::Skill, 7, 0x953 },
        { "gem.Snipe", UncutGemKind::Skill, 3, 0x954 },
        { "gem.Engage", UncutGemKind::Skill, 1, 0x955 },
        { "gem.Eviscerate", UncutGemKind::Skill, 11, 0x956 },
        { "gem.Sandblast", UncutGemKind::Skill, 13, 0x957 },
        { "gem.FrostBomb", UncutGemKind::Skill, 1, 0x958 },
        { "gem.ElementalWeakness", UncutGemKind::Skill, 7, 0x959 },
        { "gem.WindDancer", UncutGemKind::Spirit, 4, 0x95A },
        { "gem.GhostDance", UncutGemKind::Spirit, 4, 0x95B },
        { "gem.InfernalCry", UncutGemKind::Skill, 3, 0x95C },
        { "gem.WhispersOfTheDamned", UncutGemKind::Skill, 5, 0x95D },
        { "sup.MagnifiedArea2", UncutGemKind::Support, 3, 0x95E },
        { "sup.ProlongedDuration2", UncutGemKind::Support, 3, 0x95F },
        { "sup.CooldownRecovery2", UncutGemKind::Support, 4, 0x960 },
        { "sup.RapidAttacks2", UncutGemKind::Support, 4, 0x961 },
        { "sup.ElementalArmament2", UncutGemKind::Support, 2, 0x962 },
        { "sup.CloseCombat2", UncutGemKind::Support, 5, 0x963 },
        { "gem.Shroud", UncutGemKind::Skill, 1, 0x964 },
        { "gem.Despair", UncutGemKind::Skill, 9, 0x965 },
        { "gem.HeraldOfBlood", UncutGemKind::Spirit, 4, 0x966 },
        { "gem.RendingDash", UncutGemKind::Skill, 5, 0x967 },
        { "gem.Eclipse", UncutGemKind::Skill, 13, 0x968 },
        { "gem.ShockAndAwe", UncutGemKind::Skill, 13, 0x969 },
        { "gem.WhirlingBlades", UncutGemKind::Skill, 7, 0x96A },
        { "gem.LeapSlam", UncutGemKind::Skill, 7, 0x96B },
        { "gem.RavenousSwarm", UncutGemKind::Spirit, 4, 0x96C },
        { "gem.GasArrow", UncutGemKind::Skill, 7, 0x96D },
        { "gem.Intimidate", UncutGemKind::Skill, 3, 0x96E },
        { "gem.Barrage", UncutGemKind::Skill, 5, 0x96F },
        { "gem.Sunder", UncutGemKind::Skill, 9, 0x970 },
        { "gem.AncestralCry", UncutGemKind::Skill, 13, 0x971 },
        { "gem.SlicingWinds", UncutGemKind::Skill, 7, 0x972 },
        { "gem.Tornado", UncutGemKind::Skill, 11, 0x973 },
        { "gem.BladeOfNight", UncutGemKind::Skill, 3, 0x974 },
        { "gem.Comet", UncutGemKind::Skill, 11, 0x975 },
        { "gem.OilGrenade", UncutGemKind::Skill, 9, 0x976 },
        { "gem.PainOffering", UncutGemKind::Skill, 5, 0x977 },
        { "gem.Contagion", UncutGemKind::Skill, 1, 0x978 },
        { "gem.Earthshatter", UncutGemKind::Skill, 7, 0x979 },
        { "gem.ShadowAssault", UncutGemKind::Skill, 5, 0x97A },
        { "gem.EtherealKnives", UncutGemKind::Skill, 1, 0x97B },
        { "gem.IncendiaryShot", UncutGemKind::Skill, 3, 0x97C },
        { "gem.ResonatingShield", UncutGemKind::Skill, 5, 0x97D },
        { "gem.Entangle", UncutGemKind::Skill, 1, 0x97E },
        { "gem.Pounce", UncutGemKind::Skill, 3, 0x97F },
        { "gem.OrbOfStorms", UncutGemKind::Skill, 5, 0x980 },
        { "gem.FrostWall", UncutGemKind::Skill, 9, 0x981 },
        { "gem.GladiatorsProwess", UncutGemKind::Skill, 9, 0x982 },
        { "gem.IceTippedArrows", UncutGemKind::Skill, 9, 0x983 },
        { "gem.EchoingStrikes", UncutGemKind::Skill, 9, 0x984 },
        { "gem.Thunderstorm", UncutGemKind::Skill, 5, 0x985 },
        { "gem.BladeConduit", UncutGemKind::Skill, 9, 0x986 },
        { "gem.SkeletalStormMage", UncutGemKind::Spirit, 11, 0x987 },
        { "gem.LivingBomb", UncutGemKind::Skill, 3, 0x988 },
        { "gem.BladeVortex", UncutGemKind::Skill, 11, 0x989 },
        { "gem.Earthrend", UncutGemKind::Skill, 3, 0x98A },
        { "gem.Firestorm", UncutGemKind::Skill, 11, 0x98B },
        { "gem.ForgeHammer", UncutGemKind::Skill, 9, 0x98C },
        { "gem.TornadoShot", UncutGemKind::Skill, 11, 0x98D },
        { "gem.BloodiedBlade", UncutGemKind::Skill, 1, 0x98E },
        { "gem.ArmourBreaker", UncutGemKind::Skill, 3, 0x98F },
        { "gem.ManaTempest", UncutGemKind::Skill, 7, 0x990 },
        { "gem.Berserk", UncutGemKind::Spirit, 14, 0x991 },
        { "gem.Blasphemy", UncutGemKind::Spirit, 8, 0x992 },
        { "gem.ManaRemnants", UncutGemKind::Spirit, 4, 0x993 },
        { "gem.ScavengedPlating", UncutGemKind::Spirit, 4, 0x994 },
        { "gem.WitheringPresence", UncutGemKind::Spirit, 4, 0x995 },
        { "gem.OverwhelmingPresence", UncutGemKind::Spirit, 8, 0x996 },
        { "gem.EternalRage", UncutGemKind::Spirit, 14, 0x997 },
        { "gem.Convalescence", UncutGemKind::Spirit, 4, 0x998 },
        { "gem.DefianceBanner", UncutGemKind::Spirit, 8, 0x999 },
        { "gem.ProjectedMirage", UncutGemKind::Spirit, 8, 0x99A },
        { "gem.DreadBanner", UncutGemKind::Spirit, 14, 0x99B },
        { "gem.MagmaBarrier", UncutGemKind::Spirit, 4, 0x99C },
        { "gem.ElementalConflux", UncutGemKind::Spirit, 14, 0x99D },
        { "gem.GrimBargain", UncutGemKind::Spirit, 8, 0x99E },
        { "sup.Efficiency2", UncutGemKind::Support, 4, 0x99F },
        { "sup.Rage3", UncutGemKind::Support, 5, 0x9A0 },
        { "sup.HarmonicRemnants2", UncutGemKind::Support, 3, 0x9A1 },
        { "sup.AbundantRemnants2", UncutGemKind::Support, 4, 0x9A2 },
        { "sup.AncestralCall2", UncutGemKind::Support, 5, 0x9A3 },
    };
    FaultInjectableUncutAdapter cut;
    MockGen1GemInventory inventory;
    std::unordered_map<std::string, InventoryItemKey> keys;
    std::uint64_t next = 1;
    for (const auto& [id, kind, tier, form] : rows) {
        POE_CHECK(GemForms::ActiveForm(1, id) == form && !GemForms::ActiveForm(0, id));
        POE_CHECK(GemForms::RecoveryForm(1, id) == form && !GemForms::RecoveryForm(0, id));
        POE_CHECK(GemForms::FindPhysical(form) && GemForms::FindPhysical(form)->contentId == id);
        const UncutGemSpec material{ kind, tier };
        const UncutGemSpec lower{ kind, static_cast<std::uint8_t>(tier - 1) };
        POE_CHECK(UncutGems::CanEngraveGem(material, id, pack).ok);
        POE_CHECK(!UncutGems::CanEngraveGem(lower, id, pack).ok);
        POE_CHECK(std::ranges::count(UncutGems::ListEngravableGems(material, pack), id) == 1);
        POE_CHECK(std::ranges::count(UncutGems::ListEngravableGems(lower, pack), id) == 0);
        const auto wrong = kind == UncutGemKind::Skill ? UncutGemKind::Spirit : UncutGemKind::Skill;
        POE_CHECK(!UncutGems::CanEngraveGem({ wrong, 20 }, id, pack).ok);
        cut.AddUncutGem(material);
        const auto tx = UncutGems::Engrave(next, material, id, pack, cut);
        POE_CHECK(tx.ok && cut.CountUncutGem(material) == 0 && cut.CountGemForm(id) == 1);
        POE_CHECK(tx.resultingLevel == (kind == UncutGemKind::Support ? 1 : tier));
        POE_CHECK(tx.createdTracked == (kind != UncutGemKind::Support && tier > 1));
        if (tx.createdTracked) {
            POE_CHECK(tx.trackedKey);
            keys[id] = *tx.trackedKey;
        }
    }
    inventory.trackedByUid = cut.trackedByUid;
    inventory.plainCounts = cut.plainGemCounts;
    for (const auto start : { 0u, 9u }) {
        Snapshot save;
        auto& state = save.state;
        state.tree.generation = 1;
        state.slots = MakeEmptySlots();
        const auto equip = [&](std::uint8_t slot, const char* id) {
            const auto peeks = inventory.peekCalls;
            POE_CHECK(GemTransaction::EquipSkillGem(state.slots, next, slot, keys[id], id, 2, pack, inventory, 1).ok);
            POE_CHECK(inventory.peekCalls == peeks + (keys[id].IsValid() ? 1 : 0));
            POE_CHECK(state.slots[slot].gem.gemId == id && state.slots[slot].gem.socketCount == 2);
        };
        const auto count = start ? 2u : 9u;
        for (std::uint8_t i = 0; i < count; ++i) equip(i, rows[start + i].id);
        if (!start) {
            // A tracked cry cannot masquerade as another skill and displace the equipped mark.
            const auto wrongKey = keys.at("gem.InfernalCry");
            const auto peeks = inventory.peekCalls;
            const auto takes = inventory.takeCalls;
            const auto returns = inventory.returnCalls;
            const auto instance = state.slots[0].gem.instanceId;
            POE_CHECK(wrongKey.IsValid());
            POE_CHECK(!GemTransaction::EquipSkillGem(state.slots, next, 0, wrongKey, "gem.Snipe", 2, pack, inventory, 1).ok);
            POE_CHECK(inventory.peekCalls == peeks + 1 && inventory.takeCalls == takes && inventory.returnCalls == returns);
            POE_CHECK(state.slots[0].gem.instanceId == instance && inventory.trackedByUid.contains(wrongKey.uniqueId));
            constexpr std::uint8_t parents[]{ 5, 6, 0, 2, 1, 3 };
            for (unsigned n = 0; n < std::size(parents); ++n) {
                const auto* support = rows[11 + n].id;
                POE_CHECK(GemTransaction::SocketSubGem(state.slots, next, parents[n], -1, {}, support,
                    2, pack, inventory, 1).ok);
                POE_CHECK(!inventory.plainCounts.at(support));
            }
            // Rank I cannot bypass rank II's family by changing the order of socketing.
            inventory.plainCounts["sup.MagnifiedArea1"] = 1;
            POE_CHECK(!GemTransaction::SocketSubGem(state.slots, next, 5, -1, {}, "sup.MagnifiedArea1",
                2, pack, inventory, 1).ok);
            POE_CHECK(inventory.plainCounts.at("sup.MagnifiedArea1") == 1);
            POE_CHECK(AssignInput(state.inputAssignments, state.slots, SkillInputSlot::NormalAttack, 2, {}, &pack).ok);
            POE_CHECK(AssignInput(state.inputAssignments, state.slots, SkillInputSlot::PowerAttack, 3, {}, &pack).ok);
            POE_CHECK(AssignInput(state.inputAssignments, state.slots, SkillInputSlot::BowRelease, 1, {}, &pack).ok);
            state.activeAuraMask = (1u << 7) | (1u << 8);
        }
        POE_CHECK(AssignInput(state.inputAssignments, state.slots, SkillInputSlot::ShoutKey, 0, {}, &pack).ok);
        state.nextGemInstanceId = next;
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(save, dev, [&](RawSaveRecord&& r) {
            batch.records.push_back(std::move(r));
            return true;
        });
        POE_CHECK(batch.complete && DecideSave(batch, false, dev).disposition == SaveDisposition::Normal);
        const auto core = std::ranges::find(batch.records, kRecordCore, &RawSaveRecord::type);
        POE_CHECK(core != batch.records.end());
        SkyrimPoE::Runtime::PersistentState restored;
        POE_CHECK(ReadCoreRecord(*core, restored));
        POE_CHECK(restored.inputAssignments == state.inputAssignments);
        POE_CHECK(SanitizeInputAssignments(restored, &pack).empty());
        const auto spirit = std::ranges::find(batch.records, kRecordSpirit, &RawSaveRecord::type);
        POE_CHECK(spirit != batch.records.end() && spirit->version == kSpiritVersion && spirit->bytes.size() == 3);
        POE_CHECK((spirit->bytes[0] | static_cast<unsigned>(spirit->bytes[1]) << 8) == state.activeAuraMask);
        POE_CHECK(restored.nextGemInstanceId == next);
        for (std::uint8_t i = 0; i < count; ++i) {
            const auto& was = state.slots[i].gem;
            const auto& now = restored.slots[i].gem;
            POE_CHECK(restored.slots[i].occupied && now.gemId == was.gemId && now.instanceId == was.instanceId);
            POE_CHECK(now.level == was.level && now.socketedGems.size() == was.socketedGems.size());
            for (std::size_t s = 0; s < was.socketedGems.size(); ++s) {
                POE_CHECK(now.socketedGems[s].gemId == was.socketedGems[s].gemId);
                POE_CHECK(now.socketedGems[s].instanceId == was.socketedGems[s].instanceId);
            }
            POE_CHECK(GemTransaction::UnequipSkillGem(restored.slots, i, inventory).ok);
        }
    }

    // Independently validate the preview-only rows after engraving. All IDs must
    // survive an actual slot save, including active gems with secondary effects.
    static_assert(std::size(rows) == 17 + 64);
    for (std::size_t i = 17; i < std::size(rows); ++i) {
        const auto& [id, kind, tier, form] = rows[i];
        const auto* meta = pack.FindGem(id, 1);
        POE_CHECK(meta && meta->craftingTier == tier && meta->naturalMaxLevel == (kind == UncutGemKind::Support ? 1 : 20));
        const auto* content = GemForms::FindContent(id);
        POE_CHECK(content && content->ready && content->localFormId == form);
        if (kind == UncutGemKind::Support) continue;
        Snapshot save;
        auto& state = save.state;
        state.tree.generation = 1;
        state.slots = MakeEmptySlots();
        POE_CHECK(GemTransaction::EquipSkillGem(state.slots, next, 0, keys[id], id, 2, pack, inventory, 1).ok);
        POE_CHECK(state.slots[0].gem.level == tier && state.slots[0].gem.socketCount == 2);
        if (kind == UncutGemKind::Spirit) state.activeAuraMask = 1;
        const bool power = meta->kind == GemKind::Power || meta->id == "gem.Convalescence" ||
            meta->id == "gem.SkeletalStormMage" || meta->id == "gem.DefianceBanner" || meta->id == "gem.DreadBanner";
        POE_CHECK(CanAssignGemToInput(SkillInputSlot::ShoutKey, id, &pack) == power);
        if (power) POE_CHECK(AssignInput(state.inputAssignments, state.slots, SkillInputSlot::ShoutKey, 0, {}, &pack).ok);
        if (content->execution == GemForms::GemExecution::S7)
            POE_CHECK(AssignInput(state.inputAssignments, state.slots, SkillInputSlot::BowRelease, 0, {}, &pack).ok);

        if (meta->id == "gem.Pounce" || meta->id == "gem.AncestralCry" || meta->id == "gem.Eclipse") {
            const auto input = [&](SkyrimWeaponKind weapon) {
                return ResolveInput(state.inputAssignments, state.slots, SkillInputSlot::ShoutKey, { weapon }, {}, pack);
            };
            const auto unarmed = input(SkyrimWeaponKind::HandToHand);
            POE_CHECK(unarmed.slotIndex == 0 && unarmed.disabledReason == InputDisabledReason::None);
            if (meta->id == "gem.Pounce") {
                POE_CHECK(input(SkyrimWeaponKind::OneHandSword).disabledReason == InputDisabledReason::None);
                POE_CHECK(input(SkyrimWeaponKind::TwoHandAxe).disabledReason == InputDisabledReason::None);
                POE_CHECK(input(SkyrimWeaponKind::Bow).disabledReason == InputDisabledReason::WeaponMismatch);
                POE_CHECK(input(SkyrimWeaponKind::NotAWeapon).disabledReason == InputDisabledReason::WeaponMismatch);
            }
        }
        const auto link = [&](const char* key) {
            POE_CHECK(GemTransaction::SocketSubGem(state.slots, next, 0, -1, {}, key, 2, pack, inventory, 1).ok);
            POE_CHECK(!inventory.plainCounts[key]);
        };
        if (meta->id == "gem.Comet") link("sup.Efficiency2");
        if (meta->id == "gem.ArmourBreaker") {
            link("sup.Rage3");
            link("sup.AncestralCall2");
        }
        if (meta->id == "gem.ManaRemnants") {
            link("sup.HarmonicRemnants2");
            link("sup.AbundantRemnants2");
        }

        const bool holds = GemForms::HoldsSkillGem(id);
        const auto childId = meta->id == "gem.Pounce" ? "gem.SnipersMark" :
            meta->id == "gem.Blasphemy" ? "gem.Despair" : "gem.GasArrow";
        std::uint64_t childInstance{};
        if (holds) {
            GemInstance child{ .instanceId = next++, .gemId = childId, .level = 12, .quality = 17, .xp = 341, .socketCount = 4 };
            childInstance = child.instanceId;
            child.socketedGems.push_back({ .instanceId = next++, .gemId = "sup.Efficiency2", .socketCount = 0 });
            const auto key = inventory.ReturnGem(child);
            POE_CHECK(key);
            const auto attempt = [&] { return GemTransaction::SocketSubGem(state.slots, next, 0, -1,
                *key, childId, 2, pack, inventory, 1); };
            const auto taken = inventory.takeCalls;
            POE_CHECK(!attempt().ok && inventory.takeCalls == taken);
            POE_CHECK(inventory.trackedByUid.at(key->uniqueId).socketedGems.size() == 1);
            inventory.trackedByUid.at(key->uniqueId).socketedGems.clear();
            POE_CHECK(attempt().ok && inventory.takeCalls == taken + 1);
            const auto& inserted = state.slots[0].gem.socketedGems;
            POE_CHECK(inserted.size() == 1 && inserted.front().instanceId == child.instanceId);
            POE_CHECK(inserted.front().level == 12 && inserted.front().quality == 17 && inserted.front().xp == 341);
            POE_CHECK(!GemTransaction::EvaluateSupportForSlot(state.slots[0], childId, pack, 1, true).ok);
            POE_CHECK(!GemTransaction::EvaluateSupportForSlot(state.slots[0], "gem.Spark", pack, 1, true).ok);
        }
        state.nextGemInstanceId = next;
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(save, dev, [&](RawSaveRecord&& record) {
            batch.records.push_back(std::move(record));
            return true;
        });
        POE_CHECK(batch.complete && DecideSave(batch, false, dev).disposition == SaveDisposition::Normal);
        const auto core = std::ranges::find(batch.records, kRecordCore, &RawSaveRecord::type);
        POE_CHECK(core != batch.records.end());
        SkyrimPoE::Runtime::PersistentState recovered;
        POE_CHECK(ReadCoreRecord(*core, recovered));
        POE_CHECK(recovered.slots[0].gem.gemId == id && recovered.slots[0].gem.level == tier);
        const auto& before = state.slots[0].gem.socketedGems;
        const auto& after = recovered.slots[0].gem.socketedGems;
        POE_CHECK(after.size() == before.size());
        for (std::size_t j = 0; j < before.size(); ++j) {
            POE_CHECK(after[j].gemId == before[j].gemId && after[j].instanceId == before[j].instanceId);
            POE_CHECK(after[j].level == before[j].level && after[j].socketCount == before[j].socketCount);
        }
        POE_CHECK(SanitizeInputAssignments(recovered, &pack).empty() && recovered.inputAssignments == state.inputAssignments);
        if (holds) {
            auto bad = std::make_unique<Snapshot>(save);
            auto& root = bad->state.slots[0].gem;
            root.socketedGems.push_back(root.socketedGems.front());
            root.socketedGems.back().instanceId = bad->state.nextGemInstanceId++;
            POE_CHECK(!WriteSnapshot(*bad, dev, [](RawSaveRecord&&) { return true; }));
            // Preview and commit both address the child. The power/trigger, the
            // child's identity and socket count must survive upgrading in place.
            const UncutGemSpec upgrade{ UncutGemKind::Skill, 13 };
            const GemUpgradeTarget target{ .kind = GemUpgradeTargetKind::MetaSocketedGem, .slotIndex = 0, .socketIndex = 0 };
            cut.AddUncutGem(upgrade);
            const auto stock = cut.CountUncutGem(upgrade);
            root.socketedGems.pop_back();
            for (const auto* invalid : { "gem.Spark", "sup.Efficiency2" }) {
                root.socketedGems.front().gemId = invalid;
                POE_CHECK(!UncutGems::CanLevelUpGem(bad->state.slots, upgrade, target, pack, cut).ok);
                POE_CHECK(!UncutGems::LevelUp(bad->state.slots, next, upgrade, target, pack, cut).ok);
                POE_CHECK(cut.CountUncutGem(upgrade) == stock);
            }
            POE_CHECK(after.front().quality == 17 && after.front().xp == 341);
            POE_CHECK(UncutGems::CanLevelUpGem(recovered.slots, upgrade, target, pack, cut).ok);
            POE_CHECK(UncutGems::LevelUp(recovered.slots, next, upgrade, target, pack, cut).ok);
            POE_CHECK(cut.CountUncutGem(upgrade) + 1 == stock);
            POE_CHECK(recovered.slots[0].gem.level == tier &&
                recovered.slots[0].gem.instanceId == state.slots[0].gem.instanceId);
            POE_CHECK(!UncutGems::CanLevelUpGem(recovered.slots, upgrade, target, pack, cut).ok);
            const auto released = GemTransaction::UnsocketSubGem(recovered.slots, 0, -1, 0, inventory, 1, childInstance);
            POE_CHECK(released.ok && released.returnedKey && recovered.slots[0].gem.socketedGems.empty());
            auto returned = inventory.PeekTrackedGem(*released.returnedKey);
            POE_CHECK(returned && returned->instanceId == childInstance && returned->gemId == childId && returned->level == 13 &&
                returned->quality == 17 && returned->xp == 0 && returned->socketCount == 4 && returned->socketedGems.empty());
        }
        POE_CHECK(GemTransaction::UnequipSkillGem(recovered.slots, 0, inventory).ok);
    }
}
