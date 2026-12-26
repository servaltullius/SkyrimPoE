#include "test_harness.h"

#include "core/ContentCheck.h"
#include "core/EspFormCheck.h"
#include "core/GemForms.h"
#include "core/GemTransaction.h"
#include "core/ItemDisplayName.h"
#include "core/KillTracker.h"
#include "core/LootTable.h"
#include "core/ProjectileStats.h"
#include "core/SaveRecordFormat.h"
#include "core/SkillSystem.h"

#include <nlohmann/json.hpp>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <set>

using namespace SkyrimPoE::Core;
using namespace SkyrimPoE::Core::GemForms;
using namespace SkyrimPoE::Core::SaveRecord;

namespace
{
    constexpr std::array<LegacyGemKey, 28> kExpectedLegacy{{
        { "Cyclone", 0x814 }, { "SupportCastOnCriticalStrike", 0x815 }, { "IceNova", 0x816 },
        { "ShockNova", 0x817 }, { "SupportIncreasedCriticalStrikes", 0x818 }, { "SupportMeleePhysicalDamage", 0x819 },
        { "SupportBrutality", 0x81A }, { "SupportIncreasedAreaOfEffect", 0x81B }, { "SupportConcentratedEffect", 0x81C },
        { "Fireball", 0x87D }, { "FreezingPulse", 0x87E }, { "Arc", 0x87F }, { "Spark", 0x880 },
        { "SupportGreaterMultipleProjectiles", 0x881 }, { "SupportChain", 0x882 }, { "SupportFork", 0x883 },
        { "SupportPierce", 0x884 }, { "SupportSpellEcho", 0x885 }, { "Determination", 0x886 },
        { "Grace", 0x887 }, { "Discipline", 0x888 }, { "Hatred", 0x889 }, { "Wrath", 0x88A },
        { "Anger", 0x88B }, { "PurityOfElements", 0x88C }, { "HeraldOfIce", 0x88D },
        { "HeraldOfAsh", 0x88E }, { "MoltenShell", 0x88F },
    }};

    const SaveGeneration kGen0{ "poe1", 0, "3.30", "legacy", "0.1.0" };
    const SaveGeneration kGen1{ "poe2", 1, "0.5", "content", "0.1.0" };

    DataPack LoadPack(std::uint32_t generation)
    {
        DataPack pack;
        std::string error;
        const std::filesystem::path data(POE_TEST_DATA_DIR);
        const auto rel = generation == 0 ? "packs/gen0/core.json" : "packs/gen1/core.json";
        if (!pack.LoadFromFile(data / rel, &error)) {
            throw std::runtime_error(error);
        }
        return pack;
    }

    class Inventory : public IGemInventoryAdapter
    {
    public:
        std::optional<GemInstance> TakeGem(const InventoryItemKey&, std::string_view id,
            std::uint8_t sockets, std::uint64_t& nextId) override
        {
            ++takes;
            return GemInstance{ .instanceId = nextId++, .gemId = std::string(id), .socketCount = sockets };
        }

        std::optional<InventoryItemKey> ReturnGem(GemInstance) override
        {
            ++returns;
            return InventoryItemKey{ 0x14, 1 };
        }

        unsigned takes = 0;
        unsigned returns = 0;
    };

    SaveRecordBatch MakeSave(const SaveGeneration& generation)
    {
        const bool legacy = generation.contentGeneration == 0;
        GemInstance gem{ .instanceId = 42, .gemId = legacy ? "SupportCastOnCriticalStrike" : "gem.CastOnCriticalStrike",
            .level = 6, .quality = 7, .xp = legacy ? 456u : 0u, .socketCount = 2 };
        if (legacy) {
            gem.socketedGems.push_back({ .instanceId = 43, .gemId = "Spark",
                .level = 5, .quality = 4, .xp = 234, .socketCount = 1 });
            gem.socketedGems.front().socketedGems.push_back({
                .instanceId = 44, .gemId = "SupportChain", .level = 3, .quality = 2, .xp = 12
            });
        } else {
            // 세대 1(결정 269·274): 메타 젬 소켓에 주문과 보조를 한 묶음으로 두고, 보조는 레벨 1·경험치 0·자식 없음.
            gem.socketedGems.push_back({ .instanceId = 43, .gemId = "gem.Spark",
                .level = 5, .quality = 4, .xp = 0, .socketCount = 2 });
            gem.socketedGems.push_back({ .instanceId = 44, .gemId = "sup.Chain1",
                .level = 1, .quality = 2, .xp = 0, .socketCount = 0 });
        }
        Snapshot snapshot;
        snapshot.state.tree.generation = generation.contentGeneration;
        snapshot.state.slots[0] = { .occupied = true, .gem = gem };
        snapshot.tracked.push_back({ { 0xFF001002, 1234 }, true, gem });
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(snapshot, generation, [&](RawSaveRecord&& record) {
            batch.records.push_back(std::move(record));
            return true;
        });
        POE_CHECK(batch.complete);
        return batch;
    }

    RawSaveRecord& Record(SaveRecordBatch& batch, std::uint32_t type)
    {
        const auto it = std::ranges::find(batch.records, type, &RawSaveRecord::type);
        POE_CHECK(it != batch.records.end());
        return *it;
    }

    void ReplaceKey(RawSaveRecord& record, std::string_view oldKey, std::string_view newKey)
    {
        auto& bytes = record.bytes;
        const auto text = std::search(bytes.begin(), bytes.end(), oldKey.begin(), oldKey.end());
        POE_CHECK(text != bytes.end() && std::distance(bytes.begin(), text) >= sizeof(std::uint32_t));
        const auto length = static_cast<std::uint32_t>(newKey.size());
        std::memcpy(&*(text - sizeof(length)), &length, sizeof(length));
        const auto insertAt = bytes.erase(text, text + oldKey.size());
        bytes.insert(insertAt, newKey.begin(), newKey.end());
    }
}

POE_TEST("Gem form tables round trip each legacy key, content ID and physical form")
{
    POE_CHECK(kLegacyKeys.size() == 28 && kContentKeys.size() == 54 && kPhysicalForms.size() == 73);
    for (std::size_t i = 0; i < kExpectedLegacy.size(); ++i) {
        const auto& expected = kExpectedLegacy[i];
        const auto* physical = FindPhysical(expected.localFormId);
        POE_CHECK(physical && physical->legacyId == expected.gemId);
        POE_CHECK(FindLegacy(expected.gemId) == &kLegacyKeys[i]);
        POE_CHECK(kLegacyKeys[i].localFormId == expected.localFormId);
    }
    // 개발판 전용 젬까지 합친 표에서 저마다 자기 행을 찾는다. 키나 폼 번호가 겹치면 뒤의 행이 앞의 행으로 풀려 실패한다.
    for (const auto& entry : kKnownContent) {
        POE_CHECK(FindContent(entry.contentId) == &entry);
        const auto* physical = FindPhysical(entry.localFormId);
        POE_CHECK(physical && physical->contentId == entry.contentId);
    }
    for (const auto& physical : kKnownPhysical) {
        POE_CHECK(FindPhysical(physical.localFormId) == &physical);
        POE_CHECK(!physical.legacyId.empty() || !physical.contentId.empty());
        if (!physical.legacyId.empty()) POE_CHECK(LegacyReturnForm(physical.legacyId) == physical.localFormId);
        if (!physical.contentId.empty()) POE_CHECK(FindContent(physical.contentId)->localFormId == physical.localFormId);
    }
    // G1(결정 204·231): houseCARL이 차례로 준 세대 GLOB 번호를 장부에서 생성한다.
    POE_CHECK(kGenerationGlobal == 0x8E2u);
}

POE_TEST("Gem consumers keep the generation-zero IDs and apply the generation-one sets")
{
    POE_CHECK(StarterForms(0).size() == 28);
    POE_CHECK(StarterForms(0, true).size() == 19);
    POE_CHECK(StarterForms(1).empty() && StarterForms(1, true).empty());
    std::set<std::string> legacyDrops;
    for (std::size_t i = 0; i < kExpectedLegacy.size(); ++i) {
        const auto& expected = kExpectedLegacy[i];
        POE_CHECK(StarterForms(0)[i].gemId == expected.gemId);
        POE_CHECK(ActiveForm(0, expected.gemId) == expected.localFormId);
        POE_CHECK(LegacyReturnForm(expected.gemId) == expected.localFormId);
        POE_CHECK(RecoveryForm(0, expected.gemId) == expected.localFormId);
        if (i >= 9) {
            POE_CHECK(StarterForms(0, true)[i - 9].gemId == expected.gemId);
            POE_CHECK(DropIds(0)[i - 9] == expected.gemId);
            legacyDrops.emplace(expected.gemId);
        }
    }
    for (const auto& physical : kPhysicalForms) {
        const auto known = std::ranges::find(kExpectedLegacy, physical.localFormId, &LegacyGemKey::localFormId);
        POE_CHECK(IsRecoveryForm(0, physical) == (known != kExpectedLegacy.end()));
        POE_CHECK(IsRecoveryForm(1, physical));
        POE_CHECK(RecoveryForm(1, InventoryId(1, physical)) == physical.localFormId);
    }
    // P4b-1(결정 281): Spark·Archmage, P4b-2: 주문 6종·주문 보조 14종, P4b-3: 메타 2종·버프 3종. P4b-4: 전령 3종·근접 보조 5종·사이클론. P4b-5: 활 3종. 생산 표와 따로 적은 ready 46종.
    const std::set<std::string> kReadyGen1{
            "gem.LightningArrow", "gem.IceShot", "gem.PoisonBurstArrow",
            "gem.Spark", "gem.Archmage", "gem.Fireball", "gem.FrostBolt", "gem.FrostDarts", "gem.BallLightning", "gem.Arc",
            "gem.IceNova", "sup.Fork", "sup.Chain1", "sup.Pierce1", "sup.Multishot1", "sup.SpellEcho", "sup.Unleash",
            "sup.ControlledDestruction", "sup.MagnifiedArea1", "sup.ConcentratedArea", "sup.PinpointCritical",
            "sup.FirePenetration1", "sup.ColdPenetration", "sup.LightningPenetration", "sup.RapidCasting1",
            "gem.IronWard", "gem.ArcticArmour", "gem.TimeOfNeed", "gem.CastOnCriticalStrike", "gem.CastOnElementalAilment",
            "gem.HeraldOfIce", "gem.HeraldOfAsh", "gem.HeraldOfThunder", "gem.Cyclone", "sup.Brutality1", "sup.HeavySwing",
            "sup.DeadlyHerald", "sup.Aftershock1", "sup.FistOfWar1",
            "sup.Multishot2", "sup.Pierce2", "sup.Aftershock2", "sup.RapidCasting2", "gem.StormcallerArrow", "sup.Poison1", "gem.HeraldOfPlague",
            "sup.EnduringImpact1", "sup.EnduringImpact2", "gem.CombatFrenzy", "gem.ChargeRegulation"
    };
    POE_CHECK(kReadyGen1.size() == 50);
    for (const auto& entry : kContentKeys) {
        POE_CHECK(ActiveForm(0, entry.contentId) == 0 && RecoveryForm(0, entry.contentId) == 0);
        const bool ready = kReadyGen1.contains(std::string(entry.contentId));
        POE_CHECK(ActiveForm(1, entry.contentId) == (ready ? entry.localFormId : 0));
    }

    const ItemData items;
    Config config;
    config.enableLootDrops = true;
    for (const auto generation : { 0u, 1u }) {
        std::mt19937_64 rng(79281);
        std::set<std::string> observed;
        for (int i = 0; i < 15000; ++i) {
            for (const auto& drop : LootTable::RollKillDrops(35, true, false, config, items, rng,
                     MonsterRarity::Rare, 0, 0, 0, false, generation)) {
                if (drop.kind == DropKind::SkillGem) observed.insert(drop.gemId);
            }
        }
        // 세대 1 후보는 ready 젬(위 50종). 실제 드롭은 결정 239·248대로 P5에서 켠다(ContentFeatures.itemDrops).
        POE_CHECK(observed == (generation == 0 ? legacyDrops : kReadyGen1));
    }
}

POE_TEST("Gem catalog loads uninfused Spark from gen1 core and keeps the legacy catalog independent")
{
    const auto pack0 = LoadPack(0);
    const auto pack1 = LoadPack(1);
    for (const auto& key : kContentKeys) POE_CHECK(pack1.FindGem(std::string(key.contentId), 1));
    POE_CHECK(pack0.AllGems().size() == 28 && pack0.FindGem("Spark", 0));
    POE_CHECK(pack1.AllGems().size() == 54);
    POE_CHECK(!pack1.FindGem("Spark", 1) && !pack0.FindGem("gem.Spark", 0) && !pack1.FindGem("gem.Spark", 0));
    const auto* spark = pack1.FindGem("gem.Spark", 1);
    POE_CHECK(spark && spark->kind == GemKind::Spell);
    const auto* level = spark->GetLevel(1);
    POE_CHECK(level && level->manaCost == 5);
    POE_CHECK(level->GetStat("spell_minimum_base_lightning_damage") == 1);
    POE_CHECK(level->GetStat("spell_maximum_base_lightning_damage") == 10);
    POE_CHECK(level->GetStat("base_number_of_projectiles") == 4);
    POE_CHECK(level->GetStat("base_is_projectile") == 1);
}

POE_TEST("P4b-1 gen1 core loads all effects, statSets, flag stats, metadata, Cyclone and attack kinds")
{
    const auto pack1 = LoadPack(1);
    POE_CHECK(pack1.AllGems().size() == 54);

    // 1. IronWard 둘째 효과(IronWardNovaPlayer)
    const auto* ironWard = pack1.FindGem("gem.IronWard", 1);
    POE_CHECK(ironWard && ironWard->kind == GemKind::Aura);
    POE_CHECK(ironWard->naturalMaxLevel == 20 && ironWard->craftingTier == 4);
    POE_CHECK(ironWard->additionalEffects.size() == 1);
    const auto* nova = ironWard->FindAdditionalEffect("IronWardNovaPlayer");
    POE_CHECK(nova != nullptr && !nova->isSupport);
    POE_CHECK(!nova->condition.empty());
    POE_CHECK(nova->statSets.size() == 1);
    POE_CHECK(nova->statSets[0].baseFlags.contains("hit") && nova->statSets[0].baseFlags.contains("area"));
    POE_CHECK_NEAR(nova->statSets[0].GetConstantStat("active_skill_base_area_of_effect_radius"), 60.0, 1e-9);
    POE_CHECK(nova->GetLevel(1) && nova->GetLevel(1)->GetStat("is_area_damage") == 1.0);

    // 2. CoC 숨은 보조의 requireSkillTypes(Spell AND Triggerable)와 trigger_meta_gem_damage_+%_final -20
    const auto* coc = pack1.FindGem("gem.CastOnCriticalStrike", 1);
    POE_CHECK(coc && coc->kind == GemKind::Trigger && coc->craftingTier == 14 && coc->naturalMaxLevel == 20);
    POE_CHECK(coc->GetLevel(1) && coc->GetLevel(1)->spiritCost == std::optional<std::uint32_t>{ 100 });
    const auto* cocHidden = coc->FindAdditionalEffect("SupportMetaCastOnCritPlayer");
    POE_CHECK(cocHidden && cocHidden->isSupport);
    POE_CHECK(cocHidden->requireSkillTypes == (std::vector<std::string>{ "Spell", "Triggerable", "AND" }));
    POE_CHECK(cocHidden->excludeSkillTypes == (std::vector<std::string>{ "InbuiltTrigger" }));
    POE_CHECK(cocHidden->addSkillTypes == (std::vector<std::string>{ "Triggered" }));
    POE_CHECK(cocHidden->statSets.size() == 1);
    POE_CHECK_NEAR(cocHidden->statSets[0].GetConstantStat("trigger_meta_gem_damage_+%_final"), -20.0, 1e-9);
    POE_CHECK_NEAR(cocHidden->statSets[0].GetConstantStat("generic_ongoing_trigger_1_maximum_energy_per_Xms_total_cast_time"), 10.0, 1e-9);

    // 3. CoEA 숨은 보조에는 -20 피해 감폭이 없음
    const auto* coea = pack1.FindGem("gem.CastOnElementalAilment", 1);
    POE_CHECK(coea && coea->kind == GemKind::Trigger && coea->craftingTier == 14);
    const auto* coeaHidden = coea->FindAdditionalEffect("SupportMetaCastOnElementalAilmentPlayer");
    POE_CHECK(coeaHidden && coeaHidden->isSupport && coeaHidden->statSets.size() == 1);
    POE_CHECK(!coeaHidden->statSets[0].constantStats.contains("trigger_meta_gem_damage_+%_final"));
    POE_CHECK_NEAR(coeaHidden->statSets[0].GetConstantStat("generic_ongoing_trigger_1_maximum_energy_per_Xms_total_cast_time"), 10.0, 1e-9);

    // 4. HeraldOfIce 둘째 statSet(Explosion) 값
    const auto* hoi = pack1.FindGem("gem.HeraldOfIce", 1);
    POE_CHECK(hoi && hoi->kind == GemKind::Herald && hoi->craftingTier == 4);
    POE_CHECK(hoi->statSets.size() == 2);
    const auto* hoiExplosion = hoi->FindStatSet(2);
    POE_CHECK(hoiExplosion && hoiExplosion->label == "Explosion" && !hoiExplosion->condition.empty());
    POE_CHECK(hoiExplosion->baseFlags.contains("attack") && hoiExplosion->baseFlags.contains("area"));
    POE_CHECK_NEAR(hoiExplosion->GetConstantStat("active_skill_base_area_of_effect_radius"), 16.0, 1e-9);
    POE_CHECK_NEAR(hoiExplosion->GetConstantStat("active_skill_base_physical_damage_%_to_convert_to_cold"), 100.0, 1e-9);
    const auto* hoiExpLv1 = hoiExplosion->GetLevel(1);
    POE_CHECK(hoiExpLv1 && hoiExpLv1->baseMultiplier.has_value() && std::abs(*hoiExpLv1->baseMultiplier - 0.7) < 1e-9);
    POE_CHECK(hoiExpLv1->GetStat("is_area_damage") == 1.0);
    POE_CHECK(hoiExpLv1->GetStat("never_freeze") == 1.0);
    POE_CHECK(hoiExpLv1->GetStat("global_always_hit") == 1.0);

    // 5. sup.Fork 플래그 projectiles_fork = 1
    const auto* fork = pack1.FindGem("sup.Fork", 1);
    POE_CHECK(fork && fork->isSupport && fork->kind == GemKind::Support);
    POE_CHECK(fork->gemFamily == "Fork" && fork->naturalMaxLevel == 1 && fork->craftingTier == 3);
    POE_CHECK(fork->GetLevel(1) && fork->GetLevel(1)->GetStat("projectiles_fork") == 1.0);
    POE_CHECK(fork->statSets.size() == 1 && fork->statSets[0].GetLevel(1)->GetStat("projectiles_fork") == 1.0);
    POE_CHECK_NEAR(fork->GetLevel(1)->costMultiplier, 1.1, 1e-9);

    // 6. sup.DeadlyHerald 예약 가산 20 (spiritCost와 분리)
    const auto* deadly = pack1.FindGem("sup.DeadlyHerald", 1);
    POE_CHECK(deadly && deadly->isSupport && deadly->gemFamily == "Deadly Heralds");
    POE_CHECK(deadly->naturalMaxLevel == 1 && deadly->craftingTier == 3);
    POE_CHECK(deadly->GetLevel(1) && !deadly->GetLevel(1)->spiritCost.has_value());
    POE_CHECK(deadly->GetLevel(1)->spiritReservationAddition == 20);
    POE_CHECK_NEAR(deadly->GetLevel(1)->costMultiplier, 1.0, 1e-9);

    // 7. sup.Brutality1 gemFamily 및 플래그
    const auto* brutality = pack1.FindGem("sup.Brutality1", 1);
    POE_CHECK(brutality && brutality->isSupport && brutality->gemFamily == "Brutality");
    POE_CHECK(brutality->naturalMaxLevel == 1 && brutality->craftingTier == 1);
    POE_CHECK(brutality->GetLevel(1)->GetStat("deal_no_elemental_damage") == 1.0);
    POE_CHECK(brutality->GetLevel(1)->GetStat("base_deal_no_chaos_damage") == 1.0);

    // 8. sup.SpellEcho costMultiplier 1.5
    const auto* echo = pack1.FindGem("sup.SpellEcho", 1);
    POE_CHECK(echo && echo->isSupport && echo->gemFamily == "Spell Echo");
    POE_CHECK(echo->naturalMaxLevel == 1 && echo->craftingTier == 2);
    POE_CHECK(echo->GetLevel(1) && std::abs(echo->GetLevel(1)->costMultiplier - 1.5) < 1e-9);

    // 9. 사이클론 PoE2 무기 이름·요구 레벨(1 -> 0)·Tier 1
    const auto* cyclone = pack1.FindGem("gem.Cyclone", 1);
    POE_CHECK(cyclone && cyclone->kind == GemKind::AttackChannel && IsAttackGemKind(cyclone->kind));
    POE_CHECK(cyclone->craftingTier == 1 && cyclone->naturalMaxLevel == 20);
    POE_CHECK(cyclone->skillTypes.contains("Channel"));
    POE_CHECK(cyclone->weaponTypes.contains("One Hand Mace") && cyclone->weaponTypes.contains("One Hand Sword"));
    POE_CHECK(cyclone->weaponTypes.contains("Two Hand Mace") && cyclone->weaponTypes.contains("Claw"));
    POE_CHECK(!cyclone->weaponTypes.contains("One Handed Mace") && !cyclone->weaponTypes.contains("Thrusting One Handed Sword"));
    const auto* cycLv1 = cyclone->GetLevel(1);
    const auto* cycLv20 = cyclone->GetLevel(20);
    POE_CHECK(cycLv1 && cycLv1->levelRequirement == 0 && cycLv1->reqStr == 0 && cycLv1->reqDex == 0 && cycLv1->reqInt == 0);
    POE_CHECK(cycLv20 && cycLv20->levelRequirement == 90 && cycLv20->reqStr == 71 && cycLv20->reqDex == 101 && cycLv20->reqInt == 0);

    // 10. 젬별 naturalMaxLevel·Tier 및 새 GemKind 판정(54종 모두 Unknown이 아님)
    for (const auto& [id, def] : pack1.AllGems()) {
        POE_CHECK(def.kind != GemKind::Unknown);
        POE_CHECK(def.craftingTier >= 1);
        POE_CHECK(def.naturalMaxLevel == (def.isSupport ? 1 : 20));
        POE_CHECK(!def.statSets.empty());
    }
    const auto* boneshatter = pack1.FindGem("gem.Boneshatter", 1);
    const auto* earthquake = pack1.FindGem("gem.Earthquake", 1);
    const auto* rollingSlam = pack1.FindGem("gem.RollingSlam", 1);
    const auto* moltenBlast = pack1.FindGem("gem.MoltenBlast", 1);
    const auto* lightningArrow = pack1.FindGem("gem.LightningArrow", 1);
    const auto* iceShot = pack1.FindGem("gem.IceShot", 1);
    const auto* poisonBurst = pack1.FindGem("gem.PoisonBurstArrow", 1);
    POE_CHECK(boneshatter && boneshatter->kind == GemKind::AttackMelee && IsAttackGemKind(boneshatter->kind));
    POE_CHECK(boneshatter->GetLevel(1)->GetStat("crushing_blow") == 1.0);
    POE_CHECK(boneshatter->statSets[0].baseEffectiveness > 0.0 && boneshatter->statSets[0].incrementalEffectiveness > 0.0);
    POE_CHECK(earthquake && earthquake->kind == GemKind::AttackMelee && IsAttackGemKind(earthquake->kind));
    POE_CHECK(rollingSlam && rollingSlam->kind == GemKind::AttackMelee && IsAttackGemKind(rollingSlam->kind));
    POE_CHECK(moltenBlast && moltenBlast->kind == GemKind::AttackProjectile && IsAttackGemKind(moltenBlast->kind));
    POE_CHECK(lightningArrow && lightningArrow->kind == GemKind::AttackBow && IsAttackGemKind(lightningArrow->kind));
    POE_CHECK(iceShot && iceShot->kind == GemKind::AttackBow && IsAttackGemKind(iceShot->kind));
    POE_CHECK(poisonBurst && poisonBurst->kind == GemKind::AttackBow && IsAttackGemKind(poisonBurst->kind));
    POE_CHECK(!IsAttackGemKind(GemKind::Spell) && !IsAttackGemKind(GemKind::Support) &&
              !IsAttackGemKind(GemKind::Aura) && !IsAttackGemKind(GemKind::Herald) &&
              !IsAttackGemKind(GemKind::Trigger) && !IsAttackGemKind(GemKind::Guard) && !IsAttackGemKind(GemKind::Power) &&
              !IsAttackGemKind(GemKind::Unknown));

    // 11. Spark 다중 statSet(반복 키 누적) 및 플래그 1 적재 후 계산 불변
    const auto* spark = pack1.FindGem("gem.Spark", 1);
    POE_CHECK(spark && spark->statSets.size() == 2 && spark->craftingTier == 1 && spark->naturalMaxLevel == 20);
    POE_CHECK(spark->statSets[0].baseFlags.contains("spell") && spark->statSets[0].baseFlags.contains("projectile") &&
              spark->statSets[0].baseFlags.contains("duration"));
    const auto* sparkInfused = spark->FindStatSet(2);
    POE_CHECK(sparkInfused && sparkInfused->label == "Cold-Infused" && !sparkInfused->condition.empty());
    POE_CHECK(sparkInfused->GetLevel(1)->GetStat("base_number_of_projectiles") == 12.0);
    POE_CHECK(sparkInfused->GetLevel(1)->GetStat("spell_minimum_base_cold_damage") == 7.0);
    POE_CHECK(sparkInfused->GetLevel(1)->GetStat("spell_maximum_base_cold_damage") == 11.0);
    POE_CHECK(sparkInfused->GetLevel(1)->GetStat("projectiles_nova") == 1.0);
}

POE_TEST("StatEngine separates non-channel attacks from channelling passives")
{
    // 세대 0 합성 팩으로 새 공격 종류가 isAttack으로 계산되되 채널링 보정은 AttackChannel·Channel 유형에만 붙는지 확인한다.
    const auto packPath = std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen0/core.json";
    std::ifstream ifs(packPath, std::ios::binary);
    auto j = nlohmann::json::parse(ifs);
    auto meleeGem = j.at("gems").at("Cyclone");
    meleeGem["id"] = "SyntheticMelee";
    meleeGem["kind"] = "attack_melee";
    meleeGem["skillTypes"] = nlohmann::json::array({ "Attack", "Melee", "Area" });
    j["gems"]["SyntheticMelee"] = meleeGem;

    DataPack pack;
    POE_CHECK(pack.LoadFromJsonString(j.dump()));
    POE_CHECK(pack.FindGem("SyntheticMelee", 0)->kind == GemKind::AttackMelee);

    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    Layer1Input input;
    input.gemGeneration = 0;
    input.passives.incAttackDamagePct = 100.0;
    input.passives.channellingDamageIncPct = 50.0;
    input.slots[0] = { .occupied = true, .gem = { .instanceId = 1, .gemId = "Cyclone", .level = 1 } };
    input.slots[1] = { .occupied = true, .gem = { .instanceId = 2, .gemId = "SyntheticMelee", .level = 1 } };
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(pack, config));
    const auto snap = engine.GetSnapshot();
    const double cycPhys = snap->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Physical)].Average();
    const double meleePhys = snap->slotStats[1].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Physical)].Average();
    POE_CHECK(meleePhys > 0.0);
    // Cyclone은 +100%(공격) + +50%(채널링) = ×2.5, SyntheticMelee는 +100%(공격) = ×2.0
    POE_CHECK_NEAR(cycPhys / meleePhys, 2.5 / 2.0, 1e-6);
}

POE_TEST("Spark hand cast takes cost, lightning range and projectile count from the world catalog")
{
    const auto pack0 = LoadPack(0);
    const auto pack1 = LoadPack(1);
    Config config;
    config.enforceGemRequirements = true;
    StatEngine stats;
    SkillSystem skills;
    constexpr double baseMagicka = 100.0;
    for (std::uint32_t generation : { 0u, 1u, 0u }) {
        const auto& pack = generation == 0 ? pack0 : pack1;
        Layer1Input input;
        input.gemGeneration = generation;
        input.passives.resoluteTechnique = true;
        auto& slot = input.slots[0];
        slot = { .occupied = true, .gem = { .instanceId = 17, .gemId = generation == 0 ? "Spark" : "gem.Spark" } };
        stats.SetLayer1(input);
        POE_CHECK(stats.RebuildIfDirty(pack, config));
        const auto snapshot = stats.GetSnapshot();
        POE_CHECK(!snapshot->poe2Passives && snapshot->slotStats[0].requirementMet);
        const auto cast = skills.TryBuildHandCastSpell(0, *snapshot, input.slots, baseMagicka, baseMagicka, pack, config);
        POE_CHECK(cast && cast->isHandCast && cast->gemId == slot.gem.gemId);

        const auto expectedCost = ComputeMagickaScaling(baseMagicka, snapshot->poeMaxMana,
            generation == 0 ? 6.0 : 5.0, snapshot->expectedPoeMana);
        POE_CHECK_NEAR(cast->skyrimMagickaCost, expectedCost.skyrimSkillCost, 1e-9);
        POE_CHECK(cast->skyrimHealthCost == 0.0);
        const auto lightning = cast->poeBaseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
        const double expectedMax = generation == 0 ? 28.0 : 10.0;
        POE_CHECK(lightning.min == 1.0 && lightning.max == expectedMax);
        bool crit = true;
        POE_CHECK_NEAR(SkillSystem::RollTriggeredSpellSkyrimDamage(*cast, pack, config, 0.0, 0.0, crit),
            ConvertOffenseHit(1.0, snapshot->exileLevel, pack, config), 1e-9);
        POE_CHECK(!crit);
        POE_CHECK_NEAR(SkillSystem::RollTriggeredSpellSkyrimDamage(*cast, pack, config, 1.0, 0.0, crit),
            ConvertOffenseHit(expectedMax, snapshot->exileLevel, pack, config), 1e-9);
        POE_CHECK(!crit);
        const auto launched = RollCastProjectileCount(cast->projectileCount, cast->additionalProjectileChancePct,
            cast->additionalSpellProjectilesChancePct, [] { return 0.0; });
        POE_CHECK(launched == 4);
    }
}

POE_TEST("Gem use distinguishes legacy, not-ready and available while recognizing each physical form")
{
    POE_CHECK(InventoryId(0, *FindPhysical(0x880)) == "Spark");
    POE_CHECK(InventoryId(1, *FindPhysical(0x880)) == "gem.Spark");
    POE_CHECK(InventoryId(1, *FindPhysical(0x817)) == "ShockNova");
    for (const auto& entry : kLegacyKeys) {
        const auto use = ClassifyUse(0, entry.gemId);
        POE_CHECK(use.recognized && use.reason == GemUseReason::Available && UseReasonText(use.reason).empty());
    }
    const auto legacy = ClassifyUse(1, "ShockNova");
    // 미준비 견본: P4b-5부터 뼈 박살(계획 4.11)
    const auto pending = ClassifyUse(1, "gem.Boneshatter");
    const auto spark = ClassifyUse(1, "gem.Spark");
    POE_CHECK(legacy.recognized && legacy.reason == GemUseReason::Legacy && !legacy.equip && !legacy.socket && !legacy.execute);
    POE_CHECK(pending.recognized && pending.reason == GemUseReason::NotReady && !pending.equip && !pending.socket && !pending.execute);
    POE_CHECK(spark.recognized && spark.reason == GemUseReason::Available && spark.equip && spark.socket && spark.execute);
    POE_CHECK(!ClassifyUse(1, "gem.Unknown").recognized);
}

POE_TEST("Generation-one equip and socket reject before touching the inventory or slots")
{
    const auto pack0 = LoadPack(0);
    const auto pack1 = LoadPack(1);
    std::array<SkillSlot, kSkillSlotCount> slots{};
    std::uint64_t nextId = 1;
    Inventory inventory;
    POE_CHECK(GemTransaction::EquipSkillGem(slots, nextId, 0, {}, "gem.Spark", 0, pack1, inventory, 1).ok);
    // 미준비 견본: Earthquake·Boneshatter. P4b-4부터 묶음의 보조 젬은 모두 ready라 보조는 구판 젬으로만 본다.
    for (const auto id : { "ShockNova", "gem.Earthquake", "SupportChain", "gem.Boneshatter" }) {
        const auto expected = UseReasonText(ClassifyUse(1, id).reason);
        const auto equip = GemTransaction::EquipSkillGem(slots, nextId, 0, {}, id, 0, pack1, inventory, 1);
        const auto socket = GemTransaction::SocketSubGem(slots, nextId, 0, -1, {}, id, 0, pack1, inventory, 1);
        POE_CHECK(!equip.ok && equip.message == expected && !socket.ok && socket.message == expected);
        POE_CHECK(inventory.takes == 1 && inventory.returns == 0 && nextId == 2);
        POE_CHECK(slots[0].gem.gemId == "gem.Spark" && slots[0].gem.instanceId == 1 && slots[0].gem.socketedGems.empty());
    }

    // 발동 젬 연결도 세계 세대의 표로 판정한다. 구판 발동 젬과 구판 공격 칸은 세대 1에서 연결되지 않는다.
    slots[1] = { .occupied = true, .gem = { .instanceId = 2, .gemId = "SupportCastOnCriticalStrike" } };
    slots[2] = { .occupied = true, .gem = { .instanceId = 3, .gemId = "Cyclone" } };
    const auto legacyText = UseReasonText(GemUseReason::Legacy);
    const auto legacyTrigger = GemTransaction::LinkTriggerAttack(slots, 1, 2, pack1, 1);
    POE_CHECK(!legacyTrigger.ok && legacyTrigger.message == legacyText && slots[1].linkedAttackSlot == -1);
    POE_CHECK(GemTransaction::LinkTriggerAttack(slots, 1, 2, pack0, 0).ok && slots[1].linkedAttackSlot == 2);
}

POE_TEST("Generation-one execution rejects before cost and cooldown, including stale computed stats")
{
    const auto pack = LoadPack(1);
    const Config config;
    SkillSystem skills;
    StatEngine stats;
    Layer1Input input;
    input.gemGeneration = 1;
    auto& slot = input.slots[0];
    slot = { .occupied = true, .gem = { .instanceId = 17, .gemId = "gem.Spark" } };
    stats.SetLayer1(input);
    POE_CHECK(stats.RebuildIfDirty(pack, config));
    const auto snap = stats.GetSnapshot();
    POE_CHECK(snap->slotStats[0].kind == GemKind::Spell);
    POE_CHECK(snap->slotStats[0].projectileCount == 4);
    for (const auto id : { "Spark", "gem.Boneshatter" }) {
        slot.gem.gemId = id;
        auto stale = *snap;
        stale.slotStats[0].cooldownSec = 5;
        auto denied = skills.TryBuildHandCastSpell(0, stale, input.slots, 100, 100, pack, config, 100, 100);
        POE_CHECK(!denied && skills.RemainingCooldown(17) == 0.0);
        stats.SetLayer1(input);
        POE_CHECK(stats.RebuildIfDirty(pack, config));
        POE_CHECK(stats.GetSnapshot()->slotStats[0].kind == GemKind::Unknown);
    }
    slot.gem.gemId = "gem.Spark";
    auto available = skills.TryBuildHandCastSpell(0, *snap, input.slots, 100, 100, pack, config, 100, 100);
    POE_CHECK(available && available->skyrimMagickaCost > 0.0);
}

POE_TEST("GKEY and CORE preserve the recursive gem records in each generation")
{
    for (const auto& generation : { kGen0, kGen1 }) {
        auto batch = MakeSave(generation);
        const bool legacy = generation.contentGeneration == 0;
        const auto& gkey = Record(batch, kRecordGemKeys);
        const auto& core = Record(batch, kRecordCore);
        POE_CHECK(gkey.version == (legacy ? kLegacyGemKeysVersion : kGemKeysV3Version) &&
            core.version == (legacy ? 2u : 4u));
        POE_CHECK(DecideSave(batch, false, generation).disposition == SaveDisposition::Normal);
        std::vector<SkyrimPoE::Runtime::TrackedGemEntry> entries;
        POE_CHECK(ReadGemKeysRecord(gkey, entries) && entries.size() == 1);
        POE_CHECK(entries[0].isWorld && entries[0].key.ownerFormId == 0xFF001002 && entries[0].key.uniqueId == 1234);
        Snapshot restored;
        POE_CHECK(ReadCoreRecord(core, restored.state));
        restored.tracked = std::move(entries);
        for (const auto* root : { &restored.state.slots[0].gem, &restored.tracked[0].gem }) {
            POE_CHECK(root->gemId == (legacy ? "SupportCastOnCriticalStrike" : "gem.CastOnCriticalStrike"));
            POE_CHECK(root->instanceId == 42 && root->level == 6 && root->quality == 7 &&
                      root->xp == (legacy ? 456u : 0u) && root->socketCount == 2);
            const auto& child = root->socketedGems.at(0);
            POE_CHECK(child.gemId == (legacy ? "Spark" : "gem.Spark"));
            POE_CHECK(child.instanceId == 43 && child.level == 5 && child.quality == 4 &&
                      child.xp == (legacy ? 234u : 0u) && child.socketCount == (legacy ? 1u : 2u));
            const auto& support = legacy ? child.socketedGems.at(0) : root->socketedGems.at(1);
            POE_CHECK(support.gemId == (legacy ? "SupportChain" : "sup.Chain1"));
            POE_CHECK(support.instanceId == 44 && support.level == (legacy ? 3u : 1u) &&
                      support.quality == 2 && support.xp == (legacy ? 12u : 0u));
        }
        POE_CHECK(WriteSnapshot(restored, generation, [&](RawSaveRecord&& record) {
            if (record.type == kRecordGemKeys) POE_CHECK(record == gkey);
            if (record.type == kRecordCore) POE_CHECK(record == core);
            return true;
        }));
    }

    // 위치 바이트(개수 u32 + 소유자 u32 + 고유 번호 u16 뒤)는 v2/v3에서 0·1만 허용한다. v1은 0이 아니면 바닥이다.
    constexpr std::size_t kWorldByteOffset = 4 + 4 + 2;
    for (const auto& generation : { kGen0, kGen1 }) {
        auto batch = MakeSave(generation);
        auto& gkey = Record(batch, kRecordGemKeys);
        gkey.bytes.at(kWorldByteOffset) = 2;
        std::vector<SkyrimPoE::Runtime::TrackedGemEntry> entries;
        const bool legacy = generation.contentGeneration == 0;
        POE_CHECK(ReadGemKeysRecord(gkey, entries) == legacy);
        POE_CHECK((DecideSave(batch, false, generation).disposition == SaveDisposition::Preserve) == !legacy);
    }
}

POE_TEST("GKEY v2 converts to v3 and only GKEY stores the applied name")
{
    auto unnamed = MakeSave(kGen1);
    auto legacy = unnamed;
    auto& oldGkey = Record(legacy, kRecordGemKeys);
    oldGkey.version = kGemKeysVersion;
    oldGkey.bytes.resize(oldGkey.bytes.size() - sizeof(std::uint32_t));
    POE_CHECK(DecideSave(legacy, false, kGen1).disposition == SaveDisposition::Normal);

    Snapshot restored;
    POE_CHECK(ReadCoreRecord(Record(legacy, kRecordCore), restored.state));
    POE_CHECK(ReadGemKeysRecord(oldGkey, restored.tracked) && restored.tracked.size() == 1);
    POE_CHECK(restored.tracked.front().appliedName.empty());
    restored.state.tree.generation = kGen1.contentGeneration;
    POE_CHECK(WriteSnapshot(restored, kGen1, [&](RawSaveRecord&& record) {
        if (record.type == kRecordGemKeys) POE_CHECK(record == Record(unnamed, kRecordGemKeys));
        return true;
    }));

    const auto rewrite = [&] {
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(restored, kGen1, [&](RawSaveRecord&& record) {
            batch.records.push_back(std::move(record));
            return true;
        });
        return batch;
    };
    auto& name = restored.tracked.front().appliedName;
    const auto boundary = std::string(kMaxGen1NameBytes - std::string_view("젬").size(), 'A') + "젬";
    name = boundary;
    auto named = rewrite();
    POE_CHECK(named.complete && DecideSave(named, false, kGen1).disposition == SaveDisposition::Normal);
    POE_CHECK(Record(named, kRecordCore) == Record(unnamed, kRecordCore));
    std::vector<SkyrimPoE::Runtime::TrackedGemEntry> decoded;
    POE_CHECK(ReadGemKeysRecord(Record(named, kRecordGemKeys), decoded) && decoded.front().appliedName == boundary);

    for (const auto bad : { std::uint8_t{ 0 }, std::uint8_t{ 0x1F }, std::uint8_t{ 0x7F }, std::uint8_t{ 0xFF } }) {
        auto damaged = named;
        auto& bytes = Record(damaged, kRecordGemKeys).bytes;
        bytes.at(bytes.size() - boundary.size()) = bad;
        POE_CHECK(!ReadGemKeysRecord(Record(damaged, kRecordGemKeys), decoded));
        POE_CHECK(DecideSave(damaged, false, kGen1).disposition == SaveDisposition::Preserve);
        POE_CHECK(decoded.front().appliedName == boundary);
        name.assign(1, static_cast<char>(bad));
        auto invalidWrite = rewrite();
        POE_CHECK(!invalidWrite.complete);
        POE_CHECK(std::ranges::find(invalidWrite.records, kRecordGeneration, &RawSaveRecord::type) == invalidWrite.records.end());
    }
    auto oversized = named;
    auto& bytes = Record(oversized, kRecordGemKeys).bytes;
    bytes.at(bytes.size() - boundary.size() - sizeof(std::uint32_t)) = 1; // 256 -> 257.
    POE_CHECK(!ReadGemKeysRecord(Record(oversized, kRecordGemKeys), decoded));
    POE_CHECK(DecideSave(oversized, false, kGen1).disposition == SaveDisposition::Preserve);

    const std::string prefix(kMaxGen1NameBytes - 1, 'a');
    name = prefix + "젬";
    auto trimmed = rewrite();
    POE_CHECK(trimmed.complete && ReadGemKeysRecord(Record(trimmed, kRecordGemKeys), decoded));
    POE_CHECK(decoded.front().appliedName == prefix);
}

POE_TEST("Generation-one GKEY omits legacy entries before applying the save cap")
{
    Snapshot snapshot;
    snapshot.state.tree.generation = 1;
    snapshot.state.slots[0] = { .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark" } };
    for (std::uint32_t i = 0; i < kMaxListLen; ++i) {
        snapshot.tracked.push_back({ { 0xFF001002, static_cast<std::uint16_t>(i + 1) }, true,
            { .instanceId = 2 + i, .gemId = "gem.Spark", .level = 4 } });
    }
    snapshot.tracked.push_back({ { 0x14, 1 }, false, { .gemId = "SupportChain" } });
    snapshot.tracked.push_back({ { 0x14, 2 }, false, { .gemId = "gem.CastOnCriticalStrike",
        .socketedGems = { { .gemId = "gem.Spark", .socketedGems = { { .gemId = "SupportChain" } } } } } });

    SaveRecordBatch batch;
    std::vector<std::string> failures;
    std::vector<std::string> omissions;
    batch.complete = WriteSnapshot(snapshot, kGen1, [&](RawSaveRecord&& record) {
        batch.records.push_back(std::move(record));
        return true;
    }, [&](std::string_view warning) { failures.emplace_back(warning); },
        [&](std::string_view warning) { omissions.emplace_back(warning); });
    POE_CHECK(batch.complete && failures.empty());
    POE_CHECK(omissions.size() == 1 && omissions[0].contains("omitted 2"));
    POE_CHECK(DecideSave(batch, false, kGen1).disposition == SaveDisposition::Normal);

    std::vector<SkyrimPoE::Runtime::TrackedGemEntry> restored;
    POE_CHECK(ReadGemKeysRecord(Record(batch, kRecordGemKeys), restored) && restored.size() == kMaxListLen);
    for (std::size_t i = 0; i < restored.size(); ++i) {
        POE_CHECK(restored[i].key == snapshot.tracked[i].key && restored[i].isWorld);
        POE_CHECK(restored[i].gem.gemId == "gem.Spark" && restored[i].gem.level == 4);
    }
    POE_CHECK(snapshot.tracked.size() == kMaxListLen + 2);
    POE_CHECK(snapshot.tracked[kMaxListLen].gem.gemId == "SupportChain");
}

POE_TEST("Generation-one saves refuse to omit legacy gems owned by CORE slots")
{
    Snapshot snapshot;
    snapshot.state.tree.generation = 1;
    snapshot.state.slots[0] = { .occupied = true, .gem = { .instanceId = 1, .gemId = "Spark" } };

    std::vector<RawSaveRecord> records;
    std::vector<std::string> failures;
    bool omitted = false;
    POE_CHECK(!WriteSnapshot(snapshot, kGen1, [&](RawSaveRecord&& record) {
        records.push_back(std::move(record));
        return true;
    }, [&](std::string_view warning) { failures.emplace_back(warning); },
        [&](std::string_view) { omitted = true; }));
    POE_CHECK(!omitted && failures.size() == 1);
    POE_CHECK(std::ranges::find(records, kRecordCore, &RawSaveRecord::type) == records.end());
    POE_CHECK(std::ranges::find(records, kRecordGeneration, &RawSaveRecord::type) == records.end());
}

POE_TEST("Gem keys with the wrong generation preserve the original CORE and GKEY bytes")
{
    auto legacy = MakeSave(kGen0);
    auto current = MakeSave(kGen1);
    const auto preserve = [](const SaveRecordBatch& batch, const SaveGeneration& installed) {
        POE_CHECK(DecideSave(batch, false, installed).disposition == SaveDisposition::Preserve);
        std::vector<RawSaveRecord> written;
        POE_CHECK(ReplaySaveRecords(batch, [&](const RawSaveRecord& record) {
            written.push_back(record);
            return true;
        }));
        POE_CHECK(written == batch.records);
    };
    for (const auto recordType : { kRecordCore, kRecordGemKeys }) {
        auto oldMixed = legacy;
        ReplaceKey(Record(oldMixed, recordType), "SupportChain", "sup.Chain1");
        preserve(oldMixed, kGen0);
        preserve(oldMixed, kGen1);  // Before legacy cleanup.
        auto newMixed = current;
        ReplaceKey(Record(newMixed, recordType), "sup.Chain1", "SupportChain");
        preserve(newMixed, kGen1);
        ReplaceKey(Record(newMixed, recordType), "SupportChain", "sup.Unknown");
        preserve(newMixed, kGen1);
    }
    for (auto invalid : { legacy, current }) {
        const auto& installed = Record(invalid, kRecordCore).version == 2 ? kGen0 : kGen1;
        Record(invalid, kRecordGemKeys).version = 99;
        preserve(invalid, installed);
    }
    auto wrongVersion = current;
    Record(wrongVersion, kRecordGemKeys).version = 1;
    preserve(wrongVersion, kGen1);
    Record(wrongVersion, kRecordGemKeys).version = kGemKeysV3Version + 1;
    preserve(wrongVersion, kGen1);
    std::erase_if(legacy.records, [](const auto& record) { return record.type == kRecordGeneration; });
    std::erase_if(current.records, [](const auto& record) { return record.type == kRecordGeneration; });
    POE_CHECK(DecideSave(legacy, false, kGen0).disposition == SaveDisposition::Normal);
    POE_CHECK(DecideSave(legacy, false, kGen1).disposition == SaveDisposition::CleanupFromLegacy);
    preserve(current, kGen0);
    preserve(current, kGen1);
}

POE_TEST("Generation-one gem experience leaves active and socketed instances unchanged")
{
    std::array<SkillSlot, kSkillSlotCount> slots{};
    slots[0] = { .occupied = true, .gem = { .instanceId = 1, .gemId = "gem.Spark", .xp = 99 } };
    slots[0].gem.socketedGems.push_back({ .instanceId = 2, .gemId = "sup.Chain1", .xp = 99 });
    const auto noGrowth = KillTracker::ApplyGemXpToSlots(slots, 1, 1);
    POE_CHECK(noGrowth.gemsGainedXp == 0 && noGrowth.gemLevelsGained == 0);
    POE_CHECK(slots[0].gem.xp == 99 && slots[0].gem.socketedGems[0].xp == 99);
    slots[0].gem.gemId = "Spark";
    slots[0].gem.socketedGems[0].gemId = "SupportChain";
    const auto legacy = KillTracker::ApplyGemXpToSlots(slots, 1, 0);
    POE_CHECK(legacy.gemsGainedXp == 2 && legacy.gemLevelsGained == 2);
}

POE_TEST("ESP verification observes all 73 physical gems including staged and retiring records")
{
    std::vector<EspFormObservation> forms;
    ObservePhysicalForms([&](const GemForm& gem) {
        const bool missing = gem.contentId == "gem.FrostBolt";
        const bool wrongType = gem.legacyId == "ShockNova";
        forms.push_back({ gem.legacyId.empty() ? gem.contentId : gem.legacyId,
            gem.localFormId, !missing, !wrongType, true, false });
    });
    const auto result = CheckEspForms(forms);
    POE_CHECK(forms.size() == 73 && result.found == 72);
    POE_CHECK(result.missing == 1 && result.wrongType == 1 && result.failedForms == 2);
    POE_CHECK(result.reason.find("gem.FrostBolt") != std::string::npos);
    POE_CHECK(result.reason.find("ShockNova") != std::string::npos);
}

POE_TEST("P4b-1 Archmage applies mana cost and extra lightning gain to non-channelling spells matching p4b.json")
{
    const auto pack1 = LoadPack(1);
    const auto pack0 = LoadPack(0);
    Config config;
    config.enforceGemRequirements = false;

    const auto answersPath = std::filesystem::path(POE_TEST_DATA_DIR) / "poe2" / "answers" / "p4b.json";
    std::ifstream ifs(answersPath, std::ios::binary);
    POE_CHECK(ifs.good());
    const auto answers = nlohmann::json::parse(ifs);
    const auto& archmageCases = answers.at("archmage");
    POE_CHECK(archmageCases.is_array() && !archmageCases.empty());

    // 기본 최대 마나를 먼저 읽어 원하는 정확한 maxMana를 설정하는 헬퍼.
    auto makeInputWithMaxMana = [&](double targetMaxMana, int availableSpirit) {
        Layer1Input base;
        base.gemGeneration = 1;
        base.enforceGemReadiness = false;
        StatEngine probe;
        probe.SetLayer1(base);
        POE_CHECK(probe.RebuildIfDirty(pack1, config));
        const double baseMana = probe.GetSnapshot()->poeMaxMana;
        const int baseSpirit = static_cast<int>(probe.GetSnapshot()->maxSpirit);

        Layer1Input input = base;
        if (targetMaxMana <= 0.0) {
            input.bloodMagic = true;
        } else {
            input.flatMana = targetMaxMana - baseMana;
        }
        if (availableSpirit < baseSpirit && baseSpirit > 0) {
            input.passives.incSpiritPct = (static_cast<double>(availableSpirit) / static_cast<double>(baseSpirit) - 1.0) * 100.0;
        } else if (availableSpirit > baseSpirit) {
            input.passives.flatSpirit = static_cast<double>(availableSpirit - baseSpirit);
        }
        return input;
    };

    const auto* archDef = pack1.FindGem("gem.Archmage", 1);
    POE_CHECK(archDef != nullptr && !archDef->statSets.empty());

    std::size_t checkedCount = 0;
    for (const auto& entry : archmageCases) {
        const auto id = entry.at("id").get<std::string>();
        const auto& inp = entry.at("input");
        const auto& exp = entry.at("expected");
        const double tol = std::max(entry.at("tolerance").get<double>(), 1e-9);

        if (id.starts_with("archmage-level-")) {
            const auto lv = static_cast<std::uint8_t>(inp.at("level").get<int>());
            const auto& ss = archDef->statSets.front();
            const auto* ssLv = ss.GetLevel(lv);
            const auto* gemLv = archDef->GetLevel(lv);
            POE_CHECK(ssLv != nullptr && gemLv != nullptr);
            POE_CHECK_NEAR(ssLv->GetStat("archmage_max_mana_permyriad_to_add_to_non_channelled_spell_mana_cost"),
                exp.at("manaCostPermyriad").get<double>(), tol);
            POE_CHECK_NEAR(
                ss.GetConstantStat("archmage_all_damage_%_to_gain_as_lightning_to_grant_to_non_channelling_spells_per_100_max_mana"),
                exp.at("gainAsLightningPercentPer100MaxMana").get<double>(), tol);
            POE_CHECK(gemLv->spiritCost.has_value() &&
                      *gemLv->spiritCost == static_cast<std::uint32_t>(exp.at("spiritReservationFlat").get<int>()));
            POE_CHECK((ssLv->GetStat("base_deal_no_damage", 0.0) > 0.0) == exp.at("dealNoDamage").get<bool>());

            auto input = makeInputWithMaxMana(1000.0, 100);
            input.slots[0] = { .slotIndex = 0, .occupied = true,
                .gem = { .instanceId = 1, .gemId = "gem.Archmage", .level = lv, .socketCount = 2 } };
            input.activeAuraMask = 1u;
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack1, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK(snap->archmageActive && snap->slotStats[0].auraActive);
            POE_CHECK(snap->slotStats[0].dealNoDamage == exp.at("dealNoDamage").get<bool>());
            POE_CHECK_NEAR(snap->slotStats[0].baseHitDamage.TotalAverage(), 0.0, 1e-9);
            POE_CHECK(snap->slotStats[0].spiritCost == static_cast<std::uint32_t>(exp.at("spiritReservationFlat").get<int>()));
            ++checkedCount;
        } else if (id.starts_with("archmage-scaling-")) {
            const auto archLv = static_cast<std::uint8_t>(inp.at("archmageLevel").get<int>());
            const double maxMana = inp.at("maxMana").get<double>();
            auto input = makeInputWithMaxMana(maxMana, 100);
            input.slots[0] = { .slotIndex = 0, .occupied = true,
                .gem = { .instanceId = 1, .gemId = "gem.Archmage", .level = archLv, .socketCount = 2 } };
            input.activeAuraMask = 1u;
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack1, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK_NEAR(snap->poeMaxMana, maxMana, 1e-9);
            POE_CHECK(snap->archmageActive);
            POE_CHECK_NEAR(snap->archmageAdditionalManaCostNoMult, exp.at("additionalManaCostNoMult").get<double>(), tol);
            POE_CHECK_NEAR(snap->archmageGainAsLightningPct, exp.at("gainAsLightningPercent").get<double>(), tol);
            ++checkedCount;
        } else if (id.starts_with("archmage-spark-cost-")) {
            const auto sparkLv = static_cast<std::uint8_t>(inp.at("activeLevel").get<int>());
            const auto archLv = static_cast<std::uint8_t>(inp.at("archmageLevel").get<int>());
            const double maxMana = inp.at("maxMana").get<double>();
            const int spirit = inp.at("availableSpirit").get<int>();
            auto input = makeInputWithMaxMana(maxMana, spirit);
            GemInstance sparkGem{ .instanceId = 1, .gemId = inp.at("activeId").get<std::string>(), .level = sparkLv, .socketCount = 2 };
            std::uint64_t nextSupId = 10;
            for (const auto& supId : inp.at("supportIds")) {
                sparkGem.socketedGems.push_back({ .instanceId = nextSupId++, .gemId = supId.get<std::string>(), .level = 1, .socketCount = 0 });
            }
            input.slots[0] = { .slotIndex = 0, .occupied = true, .gem = sparkGem };
            input.slots[1] = { .slotIndex = 1, .occupied = true,
                .gem = { .instanceId = 2, .gemId = "gem.Archmage", .level = archLv, .socketCount = 2 } };
            input.activeAuraMask = inp.at("archmageActive").get<bool>() ? static_cast<std::uint16_t>(1u << 1) : 0u;
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack1, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK(snap->archmageActive && snap->slotStats[0].archmageApplied);
            POE_CHECK_NEAR(snap->archmageAdditionalManaCostNoMult, exp.at("additionalManaCostNoMult").get<double>(), tol);
            POE_CHECK_NEAR(snap->slotStats[0].poeManaCost, exp.at("finalManaCost").get<double>(), tol);
            ++checkedCount;
        } else if (id.starts_with("archmage-spark-damage-")) {
            const auto sparkLv = static_cast<std::uint8_t>(inp.at("activeLevel").get<int>());
            const auto archLv = static_cast<std::uint8_t>(inp.at("archmageLevel").get<int>());
            const double maxMana = inp.at("maxMana").get<double>();
            const int spirit = inp.at("availableSpirit").get<int>();
            auto input = makeInputWithMaxMana(maxMana, spirit);
            input.slots[0] = { .slotIndex = 0, .occupied = true,
                .gem = { .instanceId = 1, .gemId = inp.at("activeId").get<std::string>(), .level = sparkLv, .socketCount = 2 } };
            input.slots[1] = { .slotIndex = 1, .occupied = true,
                .gem = { .instanceId = 2, .gemId = "gem.Archmage", .level = archLv, .socketCount = 2 } };
            input.activeAuraMask = inp.at("archmageActive").get<bool>() ? static_cast<std::uint16_t>(1u << 1) : 0u;
            StatEngine engine;
            engine.SetLayer1(input);
            POE_CHECK(engine.RebuildIfDirty(pack1, config));
            const auto snap = engine.GetSnapshot();
            POE_CHECK(snap->archmageActive && snap->slotStats[0].archmageApplied);
            POE_CHECK_NEAR(snap->archmageGainAsLightningPct, exp.at("gainAsLightningPercent").get<double>(), tol);
            const auto& light = snap->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
            POE_CHECK_NEAR(light.min, exp.at("summedLightningMinBase").get<double>(), tol);
            POE_CHECK_NEAR(light.max, exp.at("summedLightningMaxBase").get<double>(), tol);
            POE_CHECK_NEAR(std::floor(light.min + 0.5), exp.at("pobRoundedHitLightningMin").get<double>(), 1e-9);
            POE_CHECK_NEAR(std::floor(light.max + 0.5), exp.at("pobRoundedHitLightningMax").get<double>(), 1e-9);
            ++checkedCount;
        } else if (id.starts_with("archmage-negative-")) {
            const auto activeId = inp.at("activeId").get<std::string>();
            const auto activeLv = static_cast<std::uint8_t>(inp.at("activeLevel").get<int>());
            const double maxMana = inp.at("maxMana").get<double>();
            const int spirit = inp.at("availableSpirit").get<int>();
            const bool archReqOn = inp.at("archmageActive").get<bool>();
            auto input = makeInputWithMaxMana(maxMana, spirit);
            if (activeId == "gem.Archmage") {
                input.slots[0] = { .slotIndex = 0, .occupied = true,
                    .gem = { .instanceId = 1, .gemId = activeId, .level = activeLv, .socketCount = 2 } };
                input.activeAuraMask = archReqOn ? 1u : 0u;
                StatEngine engine;
                engine.SetLayer1(input);
                POE_CHECK(engine.RebuildIfDirty(pack1, config));
                const auto snap = engine.GetSnapshot();
                POE_CHECK(snap->slotStats[0].dealNoDamage == exp.at("dealNoDamage").get<bool>());
                POE_CHECK_NEAR(snap->slotStats[0].baseHitDamage.TotalAverage(), exp.at("hitDamageTotal").get<double>(), tol);
                POE_CHECK(snap->slotStats[0].spiritCost == static_cast<std::uint32_t>(exp.at("spiritReservationFlat").get<int>()));
                POE_CHECK(snap->slotStats[0].auraActive == exp.at("archmageReserved").get<bool>());
            } else {
                const auto archLv = static_cast<std::uint8_t>(inp.at("archmageLevel").get<int>());
                input.slots[0] = { .slotIndex = 0, .occupied = true,
                    .gem = { .instanceId = 1, .gemId = activeId, .level = activeLv, .socketCount = 2 } };
                input.slots[1] = { .slotIndex = 1, .occupied = true,
                    .gem = { .instanceId = 2, .gemId = "gem.Archmage", .level = archLv, .socketCount = 2 } };
                input.activeAuraMask = archReqOn ? static_cast<std::uint16_t>(1u << 1) : 0u;
                StatEngine engine;
                engine.SetLayer1(input);
                POE_CHECK(engine.RebuildIfDirty(pack1, config));
                const auto snap = engine.GetSnapshot();
                POE_CHECK(snap->slotStats[0].archmageApplied == exp.at("archmageApplied").get<bool>());
                POE_CHECK_NEAR(snap->slotStats[0].poeManaCost, exp.at("finalManaCost").get<double>(), tol);
                if (exp.contains("archmageReserved")) {
                    POE_CHECK(snap->slotStats[1].auraActive == exp.at("archmageReserved").get<bool>());
                    POE_CHECK(snap->archmageActive == exp.at("archmageReserved").get<bool>());
                }
                if (exp.contains("summedLightningMinBase")) {
                    const auto& light = snap->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
                    POE_CHECK_NEAR(light.min, exp.at("summedLightningMinBase").get<double>(), tol);
                    POE_CHECK_NEAR(light.max, exp.at("summedLightningMaxBase").get<double>(), tol);
                } else {
                    const auto& light = snap->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
                    POE_CHECK_NEAR(light.min, 0.0, 1e-9);
                    POE_CHECK_NEAR(light.max, 0.0, 1e-9);
                }
            }
            ++checkedCount;
        } else {
            POE_CHECK(false);  // Unhandled archmage answer case id
        }
    }
    POE_CHECK(checkedCount == archmageCases.size());
    POE_CHECK(checkedCount == 49);

    // 1. 비번개 주문(Fireball)에도 DamageGainAsLightning이 화염 기반 피해의 일부를 번개로 추가 획득함 확인.
    {
        auto input = makeInputWithMaxMana(250.0, 100);
        input.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.Fireball", .level = 1, .socketCount = 2 } };
        input.slots[1] = { .slotIndex = 1, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "gem.Archmage", .level = 1, .socketCount = 2 } };
        input.activeAuraMask = static_cast<std::uint16_t>(1u << 1);
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack1, config));
        const auto withArch = engine.GetSnapshot();

        input.activeAuraMask = 0u;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack1, config));
        const auto withoutArch = engine.GetSnapshot();

        const auto& baseFire = withoutArch->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)];
        const auto& archFire = withArch->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Fire)];
        const auto& archLight = withArch->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
        POE_CHECK(baseFire.min > 0.0 && baseFire.max > 0.0);
        POE_CHECK_NEAR(archFire.min, baseFire.min, 1e-9);
        POE_CHECK_NEAR(archFire.max, baseFire.max, 1e-9);
        POE_CHECK_NEAR(archLight.min, baseFire.min * 0.08, 1e-9);
        POE_CHECK_NEAR(archLight.max, baseFire.max * 0.08, 1e-9);
    }

    // 2. 보조 젬의 addSkillTypes로 Channel 유형이 더해지면 Archmage가 비적용됨 확인.
    {
        const auto corePath = std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "core.json";
        std::ifstream cifs(corePath, std::ios::binary);
        auto j = nlohmann::json::parse(cifs);
        j.at("gems").at("sup.Chain1").at("effects").at(0)["addSkillTypes"] = nlohmann::json::array({ "Channel" });
        DataPack synthPack;
        POE_CHECK(synthPack.LoadFromJsonString(j.dump()));

        auto input = makeInputWithMaxMana(250.0, 100);
        input.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 2,
                .socketedGems = { { .instanceId = 10, .gemId = "sup.Chain1", .level = 1, .socketCount = 0 } } } };
        input.slots[1] = { .slotIndex = 1, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "gem.Archmage", .level = 1, .socketCount = 2 } };
        input.activeAuraMask = static_cast<std::uint16_t>(1u << 1);

        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(synthPack, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->archmageActive);
        POE_CHECK(!snap->slotStats[0].archmageApplied);
        POE_CHECK_NEAR(snap->slotStats[0].poeManaCost, 5.0, 1e-9);
        const auto& light = snap->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
        // Archmage 비적용(추가 번개 없음) + sup.Chain1의 support_chain_hit_damage_+%_final -30%(PoB sup_dex.lua:826-834) -> 1..10 × 0.7
        POE_CHECK_NEAR(light.min, 0.7, 1e-9);
        POE_CHECK_NEAR(light.max, 7.0, 1e-9);
    }

    // 3. 런타임 기본 관문(enforceGemReadiness=true): P4b-1에서 ready로 켠 Archmage는 예약·효과를 내고,
    //    Archmage 자리에 ready가 아닌 젬(뼈 박살)이 있으면 예약도 효과도 없다(P4b-4부터 예약 젬은 모두 ready).
    {
        auto input = makeInputWithMaxMana(250.0, 100);
        input.enforceGemReadiness = true;
        input.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "gem.Spark", .level = 1, .socketCount = 2 } };
        input.slots[1] = { .slotIndex = 1, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "gem.Archmage", .level = 1, .socketCount = 2 } };
        input.activeAuraMask = static_cast<std::uint16_t>(1u << 1);
        StatEngine engine;
        engine.SetLayer1(input);
        POE_CHECK(engine.RebuildIfDirty(pack1, config));
        const auto snap = engine.GetSnapshot();
        POE_CHECK(snap->archmageActive);
        POE_CHECK(snap->reservedSpirit == 100 && snap->effectiveActiveAuraMask == (1u << 1));
        POE_CHECK(snap->slotStats[0].archmageApplied);
        POE_CHECK(snap->slotStats[0].poeManaCost > 5.0);

        auto notReady = input;
        notReady.slots[1].gem.gemId = "gem.Boneshatter";
        StatEngine gated;
        gated.SetLayer1(notReady);
        POE_CHECK(gated.RebuildIfDirty(pack1, config));
        const auto gatedSnap = gated.GetSnapshot();
        POE_CHECK(!gatedSnap->archmageActive);
        POE_CHECK(gatedSnap->reservedSpirit == 0 && gatedSnap->effectiveActiveAuraMask == 0);
        POE_CHECK(!gatedSnap->slotStats[0].archmageApplied);
        POE_CHECK_NEAR(gatedSnap->slotStats[0].poeManaCost, 5.0, 1e-9);
        const auto& light = gatedSnap->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
        POE_CHECK_NEAR(light.min, 1.0, 1e-9);
        POE_CHECK_NEAR(light.max, 10.0, 1e-9);
    }

    // 4. 세대 0 입력에는 Archmage 경로가 일절 개입하지 않는다.
    {
        Layer1Input input0;
        input0.gemGeneration = 0;
        input0.flatMana = 500.0;
        input0.slots[0] = { .slotIndex = 0, .occupied = true,
            .gem = { .instanceId = 1, .gemId = "Spark", .level = 1, .socketCount = 2 } };
        input0.slots[1] = { .slotIndex = 1, .occupied = true,
            .gem = { .instanceId = 2, .gemId = "Determination", .level = 1, .socketCount = 0 } };
        input0.activeAuraMask = static_cast<std::uint16_t>(1u << 1);
        StatEngine engine;
        engine.SetLayer1(input0);
        POE_CHECK(engine.RebuildIfDirty(pack0, config));
        const auto snap0 = engine.GetSnapshot();
        POE_CHECK(!snap0->archmageActive);
        POE_CHECK_NEAR(snap0->archmageAdditionalManaCostNoMult, 0.0, 1e-9);
        POE_CHECK_NEAR(snap0->archmageGainAsLightningPct, 0.0, 1e-9);
        POE_CHECK(!snap0->slotStats[0].archmageApplied && !snap0->slotStats[0].dealNoDamage);
        POE_CHECK(!snap0->slotStats[1].dealNoDamage);
        POE_CHECK_NEAR(snap0->slotStats[0].poeManaCost, 6.0, 1e-9);
        const auto& light0 = snap0->slotStats[0].baseHitDamage.byType[static_cast<std::size_t>(DamageType::Lightning)];
        POE_CHECK_NEAR(light0.min, 1.0, 1e-9);
        POE_CHECK_NEAR(light0.max, 28.0, 1e-9);
    }
}
