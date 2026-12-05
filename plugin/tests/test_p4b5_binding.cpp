#include "test_harness.h"

#include "core/BowShotState.h"
#include "core/GemTransaction.h"
#include "core/InputAssignment.h"
#include "core/NativeBinding.h"
#include "core/SaveRecordFormat.h"

#include <algorithm>
#include <filesystem>

using namespace SkyrimPoE::Core;
using namespace SkyrimPoE::Core::SaveRecord;

namespace
{
    constexpr std::string_view kBowKey = "attack:Bow";

    const DataPack& BowPack()
    {
        static const auto pack = [] {
            DataPack result;
            std::string error;
            if (!result.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs/gen1/core.json", &error)) {
                throw std::runtime_error(error);
            }
            return result;
        }();
        return pack;
    }

    GemInstance Gem(std::string_view id, std::uint64_t instance, std::uint8_t sockets = 0)
    {
        return { .instanceId = instance, .gemId = std::string(id), .socketCount = sockets };
    }

    SaveRecordBatch WriteBowSave(const Snapshot& save, const SaveGeneration& generation)
    {
        SaveRecordBatch batch;
        batch.complete = WriteSnapshot(save, generation, [&](RawSaveRecord&& r) {
            batch.records.push_back(std::move(r));
            return true;
        });
        return batch;
    }
}

POE_TEST("P4b5 aimed first arrow can engage a neutral actor but every secondary arrow protects the player and non-hostiles")
{
    POE_CHECK(!SuppressBowActorHit(BowFlightKind::Primary, false, false, false));
    for (const auto kind : { BowFlightKind::Volley, BowFlightKind::Pierce, BowFlightKind::Fork, BowFlightKind::Chain }) {
        POE_CHECK(SuppressBowActorHit(kind, true, true, false));
        POE_CHECK(SuppressBowActorHit(kind, false, false, false));
        POE_CHECK(SuppressBowActorHit(kind, false, true, true));
        POE_CHECK(!SuppressBowActorHit(kind, false, true, false));
    }
}

POE_TEST("P4b5 arrow exit uses impact direction and the crossed part of the actor bounds")
{
    using Vec = std::array<float, 3>;
    const Vec launch{0, 1, 0}, falling{0, 3, -4}, forward{1, 0, 0};
    const auto direction = BowImpactDirection(falling, forward, launch);
    POE_CHECK_NEAR(direction[1], 0.6, 1e-6);
    POE_CHECK_NEAR(direction[2], -0.8, 1e-6);
    POE_CHECK(BowImpactDirection({}, forward, launch) == forward);
    POE_CHECK(BowImpactDirection({}, {}, launch) == launch);
    POE_CHECK(BowImpactDirection({}, {}, {}) == Vec{});
    const Vec minimum{-20, -10, 0}, maximum{20, 10, 100};
    POE_CHECK_NEAR(BowExitDistance({-20, 0, 20}, forward, minimum, maximum), 40.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({10, 0, 20}, forward, minimum, maximum), 10.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({20, 0, 20}, forward, minimum, maximum), 0.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({20, 10, 200}, forward, minimum, maximum), 0.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({-200, 0, 20}, forward, minimum, maximum, 10), 0.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({-22, 0, 20}, forward, minimum, maximum, 10), 42.0, 1e-6);
    POE_CHECK_NEAR(BowExitDistance({0, 0, 80}, {0, 0, -1}, minimum, maximum), 80.0, 1e-6);
}

POE_TEST("P4b5 pierce fork chain consume independent budgets and retain original projectile data")
{
    BowArrowFlight primary{ .power = 0.6f, .remainingPierce = 1, .remainingChain = 1, .pierceChancePct = 25.0, .canFork = true };
    primary.source.weaponDamage = 20.0f;
    const auto pierce = NextBowFlight(primary, 40, 99.0);
    POE_CHECK(pierce && pierce->kind == BowFlightKind::Pierce && pierce->piercedBefore && !pierce->forked);
    POE_CHECK(pierce->remainingPierce == 0 && pierce->remainingChain == 1 && pierce->pierceChancePct == 25.0);
    POE_CHECK(!NextBowFlight(*pierce, 40, 0.0));
    const auto chance = NextBowFlight(*pierce, 50, 24.99);
    POE_CHECK(chance && chance->kind == BowFlightKind::Pierce && chance->pierceChancePct == 0.0);
    const auto fork = NextBowFlight(*pierce, 50, 25.0);
    POE_CHECK(fork && fork->kind == BowFlightKind::Fork && !fork->piercedBefore && fork->forked && !fork->canFork);
    const auto chain = NextBowFlight(*fork, 60, 0.0);
    POE_CHECK(chain && chain->kind == BowFlightKind::Chain && chain->forked && !chain->piercedBefore);
    POE_CHECK(chain->remainingChain == 0 && chain->power == primary.power && chain->source.weaponDamage == primary.source.weaponDamage);
    POE_CHECK((chain->alreadyHit == std::vector<std::uint32_t>{ 40, 50, 60 }));
    POE_CHECK(!NextBowFlight(*chain, 70, 0.0));
    POE_CHECK(primary.alreadyHit.empty() && primary.remainingPierce == 1);
}

POE_TEST("P4b5 a relaunch can pass an already hit body once without consuming another projectile support")
{
    for (const auto kind : {BowFlightKind::Primary, BowFlightKind::Volley, BowFlightKind::Pierce, BowFlightKind::Fork, BowFlightKind::Chain}) {
        BowArrowFlight flight{ .power = 0.6f, .remainingChain = 1, .alreadyHit = {42}, .kind = kind };
        POE_CHECK(!RetryBowFlightPastActor(flight, 90));
        const auto retry = RetryBowFlightPastActor(flight, 42);
        if (kind == BowFlightKind::Primary || kind == BowFlightKind::Volley) {
            POE_CHECK(!retry);
            continue;
        }
        POE_CHECK(retry && retry->kind == kind && retry->power == flight.power);
        POE_CHECK(retry->remainingChain == flight.remainingChain && retry->alreadyHit == flight.alreadyHit);
        POE_CHECK(!RetryBowFlightPastActor(*retry, 42));
        const auto next = NextBowFlight(*retry, 90, 100.0);
        POE_CHECK(next && !next->retriedBody && next->remainingChain == 0);
        POE_CHECK(RetryBowFlightPastActor(*next, 90));
    }
}

POE_TEST("P4b5 bow release routes native and S7 roots with equipment and requirements")
{
    POE_CHECK(ParseAttackBindingId(kBowKey) == NativeAttackKind::BowShot);
    POE_CHECK(FormatAttackBindingId(NativeAttackKind::BowShot) == kBowKey);
    POE_CHECK(IsNativeAttackId(kBowKey) && IsNativeBindingId(kBowKey) && !IsNativeSpellId(kBowKey));
    POE_CHECK(!IsNativeAttackId("attack:bow") && !IsNativeAttackId("attack:Bow "));
    const std::unordered_set<std::string> expectedTypes{ "Attack", "RangedAttack", "Projectile", "Bow" };
    POE_CHECK(InferNativeAttackSkillTypes(NativeAttackKind::BowShot) == expectedTypes);

    constexpr auto release = SkillInputSlot::BowRelease;
    SkyrimPoE::Runtime::PersistentState state;
    auto& slots = state.slots;
    slots[0] = { .slotIndex = 0, .occupied = true, .gem = Gem(kBowKey, 1, 2) };
    auto resolved = ResolveInput(state.inputAssignments, slots, release, { SkyrimWeaponKind::Bow }, {}, BowPack());
    POE_CHECK(resolved.source == InputSource::Default && resolved.slotIndex == 0);
    constexpr std::array<std::string_view, 4> roots{ kBowKey, "gem.LightningArrow", "gem.IceShot", "gem.PoisonBurstArrow" };
    for (const auto root : roots) {
        slots[1] = { .slotIndex = 1, .occupied = true, .gem = Gem(root, 2, 2) };
        for (std::size_t i = 0; i < kSkillInputCount; ++i) {
            const auto input = static_cast<SkillInputSlot>(i);
            POE_CHECK(CanAssignGemToInput(input, root, &BowPack()) == (input == release));
        }
        POE_CHECK(AssignInput(state.inputAssignments, slots, release, 1, {}, &BowPack()).ok);
        resolved = ResolveInput(state.inputAssignments, slots, release, { SkyrimWeaponKind::Bow }, {}, BowPack());
        POE_CHECK(resolved.source == InputSource::Assigned && resolved.slotIndex == 1);
        POE_CHECK(resolved.disabledReason == InputDisabledReason::None && resolved.gemId == root);
        for (const auto wrong : { SkyrimWeaponKind::NotAWeapon, SkyrimWeaponKind::OneHandSword, SkyrimWeaponKind::Crossbow }) {
            resolved = ResolveInput(state.inputAssignments, slots, release, { wrong }, {}, BowPack());
            POE_CHECK(resolved.disabledReason == InputDisabledReason::WeaponMismatch);
        }
        resolved = ResolveInput(state.inputAssignments, slots, release, { SkyrimWeaponKind::Bow },
            [](const SkillSlot&) { return InputReadiness::RequirementNotMet; }, BowPack());
        POE_CHECK(resolved.disabledReason == InputDisabledReason::RequirementNotMet);
    }
}

POE_TEST("P4b5 CORE v4 persists a bow release root and rejects corrupt or misplaced bows")
{
    const SaveGeneration gen1{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };
    const SaveGeneration gen0{ "poe1", 0, "3.30", "1234567890abcdef", "0.1.0" };
    Snapshot save;
    save.state.tree.generation = 1;
    auto& slot = save.state.slots[2];
    slot = { .slotIndex = 2, .occupied = true, .gem = Gem(kBowKey, 1, 2) };
    slot.gem.socketedGems.push_back(Gem("sup.Fork", 2));
    POE_CHECK(AssignInput(save.state.inputAssignments, save.state.slots, SkillInputSlot::BowRelease, 2).ok);
    auto batch = WriteBowSave(save, gen1);
    POE_CHECK(batch.complete && DecideSave(batch, false, gen1).disposition == SaveDisposition::Normal);
    auto core = std::ranges::find(batch.records, kRecordCore, &RawSaveRecord::type);
    POE_CHECK(core != batch.records.end() && core->version == kCoreVersion);
    SkyrimPoE::Runtime::PersistentState restored;
    POE_CHECK(ReadCoreRecord(*core, restored));
    POE_CHECK(restored.slots[2].gem.gemId == kBowKey && restored.slots[2].gem.socketedGems[0].gemId == "sup.Fork");
    POE_CHECK(restored.inputAssignments == save.state.inputAssignments && SanitizeInputAssignments(restored).empty());
    const auto key = std::ranges::search(core->bytes, kBowKey);
    POE_CHECK(!key.empty());
    *std::prev(key.end()) = 'W';
    POE_CHECK(!ReadCoreRecord(*core, restored));
    POE_CHECK(DecideSave(batch, false, gen1).disposition == SaveDisposition::Preserve);
    slot.gem.socketedGems.clear();
    POE_CHECK(!WriteBowSave(save, gen0).complete);
    slot.gem.level = 0;
    POE_CHECK(!WriteBowSave(save, gen1).complete);
    slot.gem = Gem("gem.CastOnCriticalStrike", 1, 2);
    slot.gem.socketedGems.push_back(Gem(kBowKey, 2));
    POE_CHECK(!WriteBowSave(save, gen1).complete);
    slot = {};
    save.tracked.push_back({ { 0x14, 1 }, false, Gem(kBowKey, 2) });
    POE_CHECK(!WriteBowSave(save, gen1).complete);
}

POE_TEST("P4b5 bow support compatibility and application distinguish elemental effect damage")
{
    SkillSlot slot{ .occupied = true, .gem = Gem(kBowKey, 1, 5) };
    for (const auto support : { "sup.Brutality1", "sup.Multishot1", "sup.Fork", "sup.Pierce1",
             "sup.Chain1", "sup.PinpointCritical", "sup.ColdPenetration" }) {
        POE_CHECK(GemTransaction::EvaluateSupportForSlot(slot, support, BowPack(), 1, true).ok);
    }
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(slot, "sup.HeavySwing", BowPack(), 1, true).ok);
    slot.gem.socketedGems = { Gem("sup.Brutality1", 2), Gem("sup.Multishot1", 3), Gem("sup.Chain1", 4),
        Gem("sup.Fork", 5), Gem("sup.Pierce1", 6) };
    auto augment = ComputeNativeAttackAugment(slot, BowPack(), 1);
    POE_CHECK(std::ranges::all_of(augment.supportRows, &NativeSupportEvalRow::applied));
    POE_CHECK(augment.additionalProjectiles == 2 && augment.chainCount == 1 && augment.forkEnabled);
    POE_CHECK(augment.pierceCount == 1 && augment.pierceChancePct == 0.0);
    POE_CHECK(augment.dealNoElemental && augment.dealNoChaos);
    POE_CHECK(ComputeNativeAttackAugment(slot, BowPack(), 0).supportRows.empty());
    slot.gem.socketedGems = { Gem("sup.ColdPenetration", 2), Gem("sup.PinpointCritical", 3) };
    augment = ComputeNativeAttackAugment(slot, BowPack(), 1);
    POE_CHECK(!augment.supportRows[0].applied && !augment.supportRows[0].reason.empty());
    POE_CHECK(!augment.supportRows[1].applied && !augment.supportRows[1].reason.empty());
    POE_CHECK(augment.critChanceMult == 1.0 && augment.critBonusMult == 1.0);
    slot.gem.gemId = "gem.IceShot";
    augment = ComputeNativeAttackAugment(slot, BowPack(), 1);
    POE_CHECK(augment.supportRows[0].applied && augment.penetrationPct[static_cast<std::size_t>(DamageType::Cold)] > 0.0);
    POE_CHECK(augment.supportRows[1].applied && augment.critChanceMult > 1.0 && augment.critBonusMult < 1.0);
    slot.gem.gemId = "gem.LightningArrow";
    POE_CHECK(!ComputeNativeAttackAugment(slot, BowPack(), 1).supportRows[0].applied);
    slot.gem.socketedGems = { Gem("sup.Chain1", 2), Gem("sup.Chain1", 3) };
    const auto once = ComputeNativeAttackAugment(slot, BowPack());
    POE_CHECK(once.chainCount == 1 && once.supportRows[0].applied && !once.supportRows[1].applied);
    POE_CHECK(once.costMult == BowPack().FindGem("sup.Chain1", 1)->GetLevel(1)->costMultiplier);
    const auto disabled = ComputeNativeAttackAugment(slot, BowPack(), 1, [](std::string_view) { return false; });
    POE_CHECK(disabled.chainCount == 0 && disabled.hitDamageMult == 1.0 && disabled.costMult == 1.0);
    const auto* iceLevel = BowPack().FindGem("gem.IceShot", 1)->GetLevel(kMaxGemLevel);
    POE_CHECK(iceLevel && iceLevel->reqDex > 0);
    StatSnapshot requirements;
    requirements.exileLevel = iceLevel->levelRequirement;
    requirements.str = iceLevel->reqStr;
    requirements.intel = iceLevel->reqInt;
    requirements.dex = iceLevel->reqDex;
    POE_CHECK(MeetsGemRequirements(*iceLevel, requirements));
    --requirements.dex;
    POE_CHECK(!MeetsGemRequirements(*iceLevel, requirements));
}

POE_TEST("P4b5 linked bow critical uses the attack snapshot with and without Pinpoint Critical")
{
    Layer1Input input;
    input.gemGeneration = 1;
    input.baseWeaponCritChancePct = 10.0;
    input.passives.poe2 = true;
    input.passives.incAttackCritChancePct = 30.0;
    input.passives.attackCritBonusIncPct = 25.0;
    input.passives.fullLifeCritBonusMult = 1.2;
    input.passives.weapons[static_cast<std::size_t>(PassiveWeapon::TwoHand)].critChanceIncPct = 20.0;
    auto& main = input.equippedGear[static_cast<std::size_t>(EquipSlot::MainHand)];
    main.isWeapon = main.isTwoHanded = true;
    input.mainWeaponTag = "Bow";
    auto& slot = input.slots[0];
    slot = { .occupied = true, .gem = Gem("gem.IceShot", 1, 1) };
    Layer2Input combat;
    combat.charges = { 3, 3, 3 };  // PoE2 충전은 들고만 있으면 효과가 없다
    combat.fullLife = true;
    Config config;
    config.enforceGemRequirements = false;
    StatEngine engine;
    engine.SetLayer1(input);
    engine.SetLayer2(combat);
    POE_CHECK(engine.RebuildIfDirty(BowPack(), config));
    BowShotSnapshot shot;
    shot.stats = engine.GetSnapshot();
    POE_CHECK(!ResolveBowCriticalHit(shot, 0.0).critical);
    POE_CHECK(BowImpactCritical(shot, true).critical && BowImpactCritical(shot, true).damageMult == 1.0);
    shot.gemStats = ResolveBowGemStats(BowPack(), slot.gem.gemId, 1);
    const auto& skill = shot.stats->slotStats[0];
    const double chance = skill.EffectiveCritChancePct();
    const double bonus = skill.EffectiveCritDamageBonusPct();
    POE_CHECK_NEAR(chance, 15.0, 1e-6);
    POE_CHECK_NEAR(shot.stats->bowBaseCritChancePct, chance, 1e-6);
    POE_CHECK_NEAR(shot.stats->bowCritBonusPct, bonus, 1e-6);
    const auto normalCrit = ResolveBowCriticalHit(shot, chance - 0.01);
    POE_CHECK(normalCrit.critical && !ResolveBowCriticalHit(shot, chance).critical);
    POE_CHECK_NEAR(normalCrit.damageMult, 1.0 + bonus / 100.0, 1e-6);
    for (const auto root : { "gem.LightningArrow", "gem.IceShot", "gem.PoisonBurstArrow" }) {
        slot.gem.gemId = root;
        shot.gemStats = ResolveBowGemStats(BowPack(), slot.gem.gemId, 1);
        slot.gem.socketedGems = { Gem("sup.PinpointCritical", 2) };
        shot.supports = ComputeNativeAttackAugment(slot, BowPack());
        const double boostedChance = chance * 1.6;
        const auto crit = ResolveBowCriticalHit(shot, boostedChance - 0.01);
        POE_CHECK(crit.critical);
        POE_CHECK_NEAR(crit.damageMult, 1.0 + bonus * 0.7 / 100.0, 1e-6);
        shot.criticalHit = crit;
        POE_CHECK(BowImpactCritical(shot, true).critical && BowImpactCritical(shot, true).damageMult == 1.0);
        POE_CHECK(BowImpactCritical(shot, false).critical && BowImpactCritical(shot, false).damageMult == crit.damageMult);
        const auto ordinary = ResolveBowCriticalHit(shot, boostedChance);
        POE_CHECK(!ordinary.critical && ordinary.damageMult == 1.0);
    }

    input.passives.resoluteTechnique = true;
    engine.SetLayer1(input);
    POE_CHECK(engine.RebuildIfDirty(BowPack(), config));
    shot.stats = engine.GetSnapshot();
    const auto noCrit = ResolveBowCriticalHit(shot, 0.0);
    POE_CHECK(!noCrit.critical && noCrit.damageMult == 1.0);
}
