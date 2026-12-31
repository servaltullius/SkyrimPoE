#include "test_harness.h"

#include "core/DataPack.h"
#include "core/GemTransaction.h"
#include "core/NativeBinding.h"
#include "core/NativeStrikeBoost.h"
#include "core/WeaponPassives.h"
#include "core/SaveRecordFormat.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <vector>

using namespace SkyrimPoE::Core;
using namespace SkyrimPoE::Core::SaveRecord;

namespace
{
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

    class FakeGemInventory final : public IGemInventoryAdapter
    {
    public:
        std::map<std::string, int> plainCounts;
        std::vector<GemInstance> returnedGems;
        int failReturnAfterCount = -1;

        std::optional<GemInstance> TakeGem(
            const InventoryItemKey&,
            std::string_view fallbackGemId,
            std::uint8_t defaultSockets,
            std::uint64_t& nextInstanceId) override
        {
            const std::string key(fallbackGemId);
            auto it = plainCounts.find(key);
            if (it == plainCounts.end() || it->second <= 0) {
                return std::nullopt;
            }
            --it->second;
            GemInstance g;
            g.instanceId = nextInstanceId++;
            g.gemId = key;
            g.level = 1;
            g.socketCount = defaultSockets;
            return g;
        }

        std::optional<InventoryItemKey> ReturnGem(GemInstance gem) override
        {
            if (failReturnAfterCount >= 0 && static_cast<int>(returnedGems.size()) >= failReturnAfterCount) {
                return std::nullopt;
            }
            returnedGems.push_back(std::move(gem));
            return InventoryItemKey{ 0x14, static_cast<std::uint16_t>(returnedGems.size()) };
        }
    };

    NativeSpellDescriptor MakeFireballDescriptor()
    {
        NativeSpellDescriptor d;
        d.bindingId = FormatSpellBindingId("Skyrim.esm", 0x01C789);
        d.displayName = "화염구";
        d.schoolName = "파괴마법";
        d.hasDamage = true;
        d.isProjectile = true;
        d.isArea = true;
        d.isRepeatable = true;
        d.isFire = true;
        d.baseChargeTime = 0.5;
        d.baseCost = 100.0;
        return d;
    }

    NativeSpellDescriptor MakeFlamesConcentrationDescriptor()
    {
        NativeSpellDescriptor d;
        d.bindingId = FormatSpellBindingId("Skyrim.esm", 0x012FCD);
        d.displayName = "화염";
        d.schoolName = "파괴마법";
        d.hasDamage = true;
        d.isProjectile = false;
        d.isArea = false;
        d.isRepeatable = false;
        d.isFire = true;
        d.baseChargeTime = 0.0;
        d.baseCost = 14.0;
        return d;
    }
}

POE_TEST("NativeBinding: Format and parse round-trip")
{
    const auto id = FormatSpellBindingId("Skyrim.esm", 0x01C789);
    POE_CHECK(id == "spell:Skyrim.esm|01C789");
    POE_CHECK(IsNativeSpellId(id));
    POE_CHECK(IsNativeBindingId(id));

    const auto parsed = ParseSpellBindingId(id);
    POE_CHECK(parsed.has_value());
    POE_CHECK(parsed->pluginName == "Skyrim.esm");
    POE_CHECK(parsed->localFormId == 0x01C789u);

    const auto esl = FormatSpellBindingId("MysticismMagic.esp", 0x805);
    POE_CHECK(esl == "spell:MysticismMagic.esp|000805");
    const auto parsedEsl = ParseSpellBindingId(esl);
    POE_CHECK(parsedEsl.has_value());
    POE_CHECK(parsedEsl->pluginName == "MysticismMagic.esp");
    POE_CHECK(parsedEsl->localFormId == 0x805u);

    POE_CHECK(!IsNativeSpellId("gem.Fireball"));
    POE_CHECK(!ParseSpellBindingId("spell:").has_value());
    POE_CHECK(!ParseSpellBindingId("spell:|01C789").has_value());
    POE_CHECK(!ParseSpellBindingId("spell:Skyrim.esm|").has_value());
    POE_CHECK(!ParseSpellBindingId("spell:Skyrim.esm|XYZ").has_value());
    POE_CHECK(!ParseSpellBindingId("spell:Skyrim.esm|000000").has_value());
    POE_CHECK(!ParseSpellBindingId("spell:Skyrim.esm|1000000").has_value());
}

POE_TEST("NativeBinding: meta delivery classes follow the F1-verified means (decision 305)")
{
    NativeSpellDescriptor d{};
    d.delivery = NativeDelivery::Aimed;
    d.projectileKind = NativeProjectileKind::Missile;
    POE_CHECK(ClassifyNativeMetaDelivery(d) == NativeMetaDelivery::AimedProjectile);
    d.projectileKind = NativeProjectileKind::Beam;
    POE_CHECK(ClassifyNativeMetaDelivery(d) == NativeMetaDelivery::AimedProjectile);
    d.projectileKind = NativeProjectileKind::Lobber;
    POE_CHECK(ClassifyNativeMetaDelivery(d) == NativeMetaDelivery::Unverified);
    d.projectileKind = NativeProjectileKind::None;
    d.delivery = NativeDelivery::Self;
    POE_CHECK(ClassifyNativeMetaDelivery(d) == NativeMetaDelivery::SelfCast);
    d.hasHazard = true;  // 눈보라: 자기 중심 위험 지대는 즉시 시전으로 확인됨
    POE_CHECK(ClassifyNativeMetaDelivery(d) == NativeMetaDelivery::SelfCast);
    d.hasCloak = true;   // 망토: 효과 값 전달이 엇갈려 확인 전
    POE_CHECK(ClassifyNativeMetaDelivery(d) == NativeMetaDelivery::Unverified);
    for (const auto delivery : { NativeDelivery::Touch, NativeDelivery::TargetActor, NativeDelivery::TargetLocation,
             NativeDelivery::Unknown }) {
        NativeSpellDescriptor other{};
        other.delivery = delivery;
        other.projectileKind = NativeProjectileKind::Missile;
        POE_CHECK(ClassifyNativeMetaDelivery(other) == NativeMetaDelivery::Unverified);
    }
}

POE_TEST("NativeBinding: Power charges ride the shot power only for measured projectile kinds")
{
    const auto make = [](NativeDelivery delivery, NativeProjectileKind kind) {
        NativeSpellDescriptor d{};
        d.delivery = delivery;
        d.projectileKind = kind;
        d.powerAffectsMagnitude = true;
        return d;
    };
    POE_CHECK(NativeShotCarriesPower(make(NativeDelivery::Aimed, NativeProjectileKind::Missile)));
    POE_CHECK(NativeShotCarriesPower(make(NativeDelivery::Aimed, NativeProjectileKind::Beam)));
    POE_CHECK(NativeShotCarriesPower(make(NativeDelivery::TargetLocation, NativeProjectileKind::Lobber)));
    // 세기를 재지 않은 종류, 투사체가 없는 전달, 파생 주문이 피해를 주는 주문은 주문에 건 배율을 쓴다.
    POE_CHECK(!NativeShotCarriesPower(make(NativeDelivery::Aimed, NativeProjectileKind::Cone)));
    POE_CHECK(!NativeShotCarriesPower(make(NativeDelivery::Aimed, NativeProjectileKind::Flame)));
    POE_CHECK(!NativeShotCarriesPower(make(NativeDelivery::Self, NativeProjectileKind::None)));
    POE_CHECK(!NativeShotCarriesPower(make(NativeDelivery::Touch, NativeProjectileKind::Missile)));
    auto noFlag = make(NativeDelivery::Aimed, NativeProjectileKind::Missile);
    noFlag.powerAffectsMagnitude = false;
    POE_CHECK(!NativeShotCarriesPower(noFlag));
    POE_CHECK(!NativeShotCarriesPower(make(NativeDelivery::TargetActor, NativeProjectileKind::Missile)));
    POE_CHECK(!NativeShotCarriesPower(make(NativeDelivery::Aimed, NativeProjectileKind::Barrier)));
    POE_CHECK(!NativeShotCarriesPower(make(NativeDelivery::Aimed, NativeProjectileKind::Arrow)));
    auto hazard = make(NativeDelivery::TargetLocation, NativeProjectileKind::Lobber);
    hazard.hasHazard = true;
    POE_CHECK(!NativeShotCarriesPower(hazard));
    auto cloak = make(NativeDelivery::Aimed, NativeProjectileKind::Missile);
    cloak.hasCloak = true;
    POE_CHECK(!NativeShotCarriesPower(cloak));
}

POE_TEST("NativeBinding: Only repeatable spells infer Triggerable")
{
    const auto repeatableTypes = InferNativeSpellSkillTypes(MakeFireballDescriptor());
    POE_CHECK(repeatableTypes.contains("Triggerable") && !repeatableTypes.contains("Channel"));

    const auto concentrationTypes = InferNativeSpellSkillTypes(MakeFlamesConcentrationDescriptor());
    POE_CHECK(concentrationTypes.contains("Channel") && !concentrationTypes.contains("Triggerable"));
}

POE_TEST("NativeBinding: Auto-tag inference and support compatibility")
{
    const auto pack = LoadGen1Pack();

    const auto fireball = MakeFireballDescriptor();
    const auto fbTypes = InferNativeSpellSkillTypes(fireball);
    POE_CHECK(pack.CanSupportApplyToTypes("sup.Multishot1", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.Pierce1", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.Fork", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.Chain1", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.SpellEcho", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.Unleash", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.ControlledDestruction", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.MagnifiedArea1", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.ConcentratedArea", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.PinpointCritical", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.FirePenetration1", fbTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.RapidCasting1", fbTypes, nullptr, 1));

    const auto flames = MakeFlamesConcentrationDescriptor();
    const auto flTypes = InferNativeSpellSkillTypes(flames);
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.Multishot1", flTypes, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.Pierce1", flTypes, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.Fork", flTypes, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.Chain1", flTypes, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.SpellEcho", flTypes, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.Unleash", flTypes, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.MagnifiedArea1", flTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.ControlledDestruction", flTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.PinpointCritical", flTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.FirePenetration1", flTypes, nullptr, 1));
    POE_CHECK(pack.CanSupportApplyToTypes("sup.RapidCasting1", flTypes, nullptr, 1));
}

POE_TEST("NativeBinding: hand casts reserve a surcharge while concentration keeps the engine's rate")
{
    const auto pack = LoadGen1Pack();
    const auto check = [&](const NativeSpellDescriptor& desc) {
        SkillSlot slot;
        slot.occupied = true;
        slot.gem = { .instanceId = 21, .gemId = desc.bindingId, .socketCount = 1 };
        slot.gem.socketedGems.push_back({ .instanceId = 22, .gemId = "sup.FirePenetration1" });
        const auto aug = ComputeNativeSpellAugment(slot, desc, pack, nullptr, false);
        POE_CHECK(aug.valid && aug.supportRows.size() == 1 && aug.supportRows.front().applied);
        POE_CHECK(aug.penetrationPct[static_cast<std::size_t>(DamageType::Fire)] > 0);
        return aug;
    };
    const auto direct = check(MakeFireballDescriptor());
    const auto channel = check(MakeFlamesConcentrationDescriptor());
    POE_CHECK_NEAR(direct.manaCostMult, 1.2, 1e-8);
    POE_CHECK(!direct.manaCostFloor && channel.manaCostFloor && channel.manaCostMult == 1.0);
    POE_CHECK(NativeHandCostMultiplier(0.60, true) == 1 && NativeHandCostMultiplier(1.01, true) == 1);
    POE_CHECK(NativeHandCostMultiplier(1.02, true) == 1.02 && NativeHandCostMultiplier(5, true) == 4);
    POE_CHECK(NativeHandCostMultiplier(1.5, false) == 1);
}

POE_TEST("NativeBinding: ComputeAugment and duplicate support rejection")
{
    const auto pack = LoadGen1Pack();
    const auto fireball = MakeFireballDescriptor();

    SkillSlot slot;
    slot.slotIndex = 0;
    slot.occupied = true;
    slot.gem.instanceId = 100;
    slot.gem.gemId = fireball.bindingId;
    slot.gem.socketCount = 5;
    slot.gem.socketedGems = {
        GemInstance{ .instanceId = 101, .gemId = "sup.Multishot1" },
        GemInstance{ .instanceId = 102, .gemId = "sup.Fork" },
        GemInstance{ .instanceId = 103, .gemId = "sup.SpellEcho" },
        GemInstance{ .instanceId = 104, .gemId = "sup.RapidCasting1" },
        GemInstance{ .instanceId = 105, .gemId = "sup.Multishot1" } // duplicate must be rejected
    };

    const auto aug = ComputeNativeSpellAugment(slot, fireball, pack, nullptr, false, 1);
    POE_CHECK(aug.valid);
    POE_CHECK(aug.additionalProjectiles == 2u);
    POE_CHECK(aug.forkEnabled);
    POE_CHECK(aug.echoCascades == 1u);
    // RapidCasting(+15% inc) * Multishot(-20% less) * SpellEcho(-30% less) = 1.15 * 0.80 * 0.70 = 0.644
    POE_CHECK_NEAR(aug.castSpeedMult, 1.15 * 0.80 * 0.70, 0.01);
    POE_CHECK_NEAR(aug.damageMult, 0.65, 0.01); // Multishot -35% less damage
    POE_CHECK(aug.supportRows.size() == 5u);
    POE_CHECK(aug.supportRows[0].applied);
    POE_CHECK(aug.supportRows[1].applied);
    POE_CHECK(aug.supportRows[2].applied);
    POE_CHECK(aug.supportRows[3].applied);
    POE_CHECK(!aug.supportRows[4].applied);

    // Solo Rapid Casting increases cast speed by +15%
    SkillSlot rapidSlot;
    rapidSlot.slotIndex = 2;
    rapidSlot.occupied = true;
    rapidSlot.gem.instanceId = 150;
    rapidSlot.gem.gemId = fireball.bindingId;
    rapidSlot.gem.socketCount = 2;
    rapidSlot.gem.socketedGems = {
        GemInstance{ .instanceId = 151, .gemId = "sup.RapidCasting1" }
    };
    const auto rapidAug = ComputeNativeSpellAugment(rapidSlot, fireball, pack, nullptr, false, 1);
    POE_CHECK(rapidAug.valid);
    POE_CHECK_NEAR(rapidAug.castSpeedMult, 1.15, 0.01);

    // Controlled Destruction disables crits and boosts damage
    SkillSlot cdSlot;
    cdSlot.slotIndex = 1;
    cdSlot.occupied = true;
    cdSlot.gem.instanceId = 200;
    cdSlot.gem.gemId = fireball.bindingId;
    cdSlot.gem.socketCount = 2;
    cdSlot.gem.socketedGems = {
        GemInstance{ .instanceId = 201, .gemId = "sup.ControlledDestruction" },
        GemInstance{ .instanceId = 202, .gemId = "sup.FirePenetration1" }
    };
    const auto cdAug = ComputeNativeSpellAugment(cdSlot, fireball, pack, nullptr, false, 1);
    POE_CHECK(cdAug.valid);
    POE_CHECK(cdAug.cannotCrit);
    POE_CHECK(cdAug.damageMult > 1.2);
    POE_CHECK(cdAug.penetrationPct[static_cast<std::size_t>(DamageType::Fire)] > 10.0);
}

POE_TEST("NativeBinding: GemTransaction bind, socket, unequip, and uninstall")
{
    const auto pack = LoadGen1Pack();
    const auto fireball = MakeFireballDescriptor();
    const auto fbTypes = InferNativeSpellSkillTypes(fireball);

    std::array<SkillSlot, kSkillSlotCount> slots{};
    for (std::size_t i = 0; i < slots.size(); ++i) {
        slots[i].slotIndex = static_cast<std::uint8_t>(i);
    }
    std::uint64_t nextId = 1;
    FakeGemInventory inv;
    inv.plainCounts["sup.Multishot1"] = 2;
    inv.plainCounts["sup.Fork"] = 1;

    // Bind native spell into slot 0
    const auto bindRes = GemTransaction::BindNativeSkill(slots, nextId, 0, fireball.bindingId, 2, inv);
    POE_CHECK(bindRes.ok);
    POE_CHECK(slots[0].occupied);
    POE_CHECK(slots[0].gem.gemId == fireball.bindingId);
    POE_CHECK(slots[0].gem.socketCount == 2u);

    // Duplicate binding into slot 1 must fail
    const auto dupRes = GemTransaction::BindNativeSkill(slots, nextId, 1, fireball.bindingId, 2, inv);
    POE_CHECK(!dupRes.ok);

    // Socket Multishot1 and Fork into native slot 0
    const auto sock1 = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, InventoryItemKey{}, "sup.Multishot1", 2, pack, inv, 1, {}, &fbTypes);
    POE_CHECK(sock1.ok);
    const auto sock2 = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, InventoryItemKey{}, "sup.Fork", 2, pack, inv, 1, {}, &fbTypes);
    POE_CHECK(sock2.ok);
    POE_CHECK(slots[0].gem.socketedGems.size() == 2u);

    // Unequip native slot: must return ONLY the 2 support gems, NEVER the virtual "spell:..." binding
    const auto unequipRes = GemTransaction::UnequipSkillGem(slots, 0, inv);
    POE_CHECK(unequipRes.ok);
    POE_CHECK(!slots[0].occupied);
    POE_CHECK(inv.returnedGems.size() == 2u);
    for (const auto& g : inv.returnedGems) {
        POE_CHECK(!IsNativeBindingId(g.gemId));
    }

    // Re-bind + socket 1 support and test ReturnSlottedGemsForUninstall
    inv.returnedGems.clear();
    POE_CHECK(GemTransaction::BindNativeSkill(slots, nextId, 2, fireball.bindingId, 2, inv).ok);
    POE_CHECK(GemTransaction::SocketSubGem(
        slots, nextId, 2, -1, InventoryItemKey{}, "sup.Multishot1", 2, pack, inv, 1, {}, &fbTypes).ok);

    std::vector<std::string> uninstallReturned;
    GemTransaction::ReturnSlottedGemsForUninstall(
        slots, [&](const GemInstance& g) {
            uninstallReturned.push_back(g.gemId);
            return true;
        });
    POE_CHECK(uninstallReturned.size() == 1u);
    POE_CHECK(uninstallReturned[0] == "sup.Multishot1");
    POE_CHECK(!slots[2].occupied);
}

POE_TEST("NativeBinding: SaveRecord round-trip and GKEY bag rejection")
{
    const SaveGeneration gen1Pack{ "poe2", 1, "0.5", "1234567890abcdef", "0.1.0" };
    const auto fireballId = FormatSpellBindingId("Skyrim.esm", 0x01C789);

    Snapshot save;
    save.state.exileLevel = 12;
    save.state.slots[0].occupied = true;
    save.state.slots[0].gem = GemInstance{
        .instanceId = 50,
        .gemId = fireballId,
        .level = 1,
        .socketCount = 3
    };
    save.state.slots[0].gem.socketedGems.push_back(GemInstance{
        .instanceId = 51, .gemId = "sup.Multishot1", .level = 1, .socketCount = 0
    });
    save.state.slots[0].gem.socketedGems.push_back(GemInstance{
        .instanceId = 52, .gemId = "sup.Fork", .level = 1, .socketCount = 0
    });
    save.state.tree.generation = 1;

    SaveRecordBatch batch;
    batch.complete = WriteSnapshot(save, gen1Pack, [&](RawSaveRecord&& record) {
        batch.records.push_back(std::move(record));
        return true;
    });
    POE_CHECK(batch.complete);

    const auto decision = DecideSave(batch, false, gen1Pack);
    POE_CHECK(decision.disposition == SaveDisposition::Normal);

    const RawSaveRecord* coreRec = nullptr;
    for (const auto& rec : batch.records) {
        if (rec.type == kRecordCore) {
            coreRec = &rec;
            break;
        }
    }
    POE_CHECK(coreRec != nullptr);

    SkyrimPoE::Runtime::PersistentState restored;
    POE_CHECK(ReadCoreRecord(*coreRec, restored));
    POE_CHECK(restored.slots[0].occupied);
    POE_CHECK(restored.slots[0].gem.gemId == fireballId);
    POE_CHECK(restored.slots[0].gem.socketCount == 3u);
    POE_CHECK(restored.slots[0].gem.socketedGems.size() == 2u);
    POE_CHECK(restored.slots[0].gem.socketedGems[0].gemId == "sup.Multishot1");
    POE_CHECK(restored.slots[0].gem.socketedGems[1].gemId == "sup.Fork");

    // Virtual native spell binding must NEVER be accepted as a tracked bag gem (GKEY)
    Snapshot badBagSave = save;
    badBagSave.tracked.push_back({ { 0x14, 7 }, false, save.state.slots[0].gem });
    SaveRecordBatch badBatch;
    badBatch.complete = WriteSnapshot(badBagSave, gen1Pack, [&](RawSaveRecord&& record) {
        badBatch.records.push_back(std::move(record));
        return true;
    });
    POE_CHECK(!badBatch.complete);
}

POE_TEST("NativeBinding: Non-null snapshot keeps support-only penetration and enforces Resolute Technique")
{
    const auto pack = LoadGen1Pack();
    const auto fireball = MakeFireballDescriptor();

    SkillSlot slot;
    slot.slotIndex = 0;
    slot.occupied = true;
    slot.gem.instanceId = 300;
    slot.gem.gemId = fireball.bindingId;
    slot.gem.socketCount = 2;
    slot.gem.socketedGems = {
        GemInstance{ .instanceId = 301, .gemId = "sup.FirePenetration1" }
    };

    StatSnapshot snap;
    snap.exileLevel = 50;
    snap.str = 100;
    snap.dex = 100;
    snap.intel = 100;
    snap.resoluteTechnique = true;
    snap.penetrationPct[static_cast<std::size_t>(DamageType::Fire)] = 25.0; // passive pen must NOT be duplicated into aug!

    const auto aug = ComputeNativeSpellAugment(slot, fireball, pack, &snap, true, 1);
    POE_CHECK(aug.valid);
    POE_CHECK(aug.cannotCrit);
    POE_CHECK_NEAR(aug.critChancePct, 0.0, 1e-6);
    // FirePenetration1 is +30% fire pen; passive +25% must NOT be double-added here (MonsterRuntime applies snap->penetrationPct)
    POE_CHECK_NEAR(aug.penetrationPct[static_cast<std::size_t>(DamageType::Fire)], 30.0, 0.01);
}

POE_TEST("NativeBinding: Partial ReturnGem failure sets partialSlotMutation without duplicating supports")
{
    const auto pack = LoadGen1Pack();
    const auto fireball = MakeFireballDescriptor();
    const auto fbTypes = InferNativeSpellSkillTypes(fireball);

    std::array<SkillSlot, kSkillSlotCount> slots{};
    for (std::size_t i = 0; i < slots.size(); ++i) {
        slots[i].slotIndex = static_cast<std::uint8_t>(i);
    }
    std::uint64_t nextId = 1;
    FakeGemInventory inv;
    inv.plainCounts["sup.Multishot1"] = 1;
    inv.plainCounts["sup.Fork"] = 1;
    inv.plainCounts["sup.RapidCasting1"] = 1;

    POE_CHECK(GemTransaction::BindNativeSkill(slots, nextId, 0, fireball.bindingId, 2, inv).ok);
    POE_CHECK(GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, InventoryItemKey{}, "sup.Multishot1", 2, pack, inv, 1, {}, &fbTypes).ok);
    POE_CHECK(GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, InventoryItemKey{}, "sup.Fork", 2, pack, inv, 1, {}, &fbTypes).ok);

    // Full socket must reject 3rd support
    const auto fullRes = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, InventoryItemKey{}, "sup.RapidCasting1", 2, pack, inv, 1, {}, &fbTypes);
    POE_CHECK(!fullRes.ok);

    // Simulate ReturnGem succeeding for 1st support (Multishot1) and failing for 2nd (Fork)
    inv.failReturnAfterCount = 1;
    const auto unequipRes = GemTransaction::UnequipSkillGem(slots, 0, inv);
    POE_CHECK(!unequipRes.ok);
    POE_CHECK(unequipRes.partialSlotMutation);
    POE_CHECK(inv.returnedGems.size() == 1u);
    POE_CHECK(inv.returnedGems[0].gemId == "sup.Multishot1");
    // Slot must still be occupied with ONLY the unreturned 2nd support ("sup.Fork"), zero duplication!
    POE_CHECK(slots[0].occupied);
    POE_CHECK(slots[0].gem.socketedGems.size() == 1u);
    POE_CHECK(slots[0].gem.socketedGems[0].gemId == "sup.Fork");

    // Replacing an occupied slot cleanly returns the remaining support once ReturnGem recovers
    inv.failReturnAfterCount = -1;
    const auto flames = MakeFlamesConcentrationDescriptor();
    const auto replaceRes = GemTransaction::BindNativeSkill(slots, nextId, 0, flames.bindingId, 2, inv);
    POE_CHECK(replaceRes.ok);
    POE_CHECK(slots[0].gem.gemId == flames.bindingId);
    POE_CHECK(inv.returnedGems.size() == 2u);
    POE_CHECK(inv.returnedGems[1].gemId == "sup.Fork");

    // Incompatible support on concentration spell (Flames) must be rejected
    const auto flTypes = InferNativeSpellSkillTypes(flames);
    inv.plainCounts["sup.Multishot1"] = 1;
    const auto badSupRes = GemTransaction::SocketSubGem(
        slots, nextId, 0, -1, InventoryItemKey{}, "sup.Multishot1", 2, pack, inv, 1, {}, &flTypes);
    POE_CHECK(!badSupRes.ok);
    POE_CHECK(slots[0].gem.socketedGems.empty());
}

POE_TEST("NativeBinding: per-shot damage scale for forked, pierced and seal-repeat shots (decision 297)")
{
    const auto pack = LoadGen1Pack();
    const auto fireball = MakeFireballDescriptor();
    const auto makeSlot = [&](std::vector<std::string> supports) {
        SkillSlot slot;
        slot.slotIndex = 0;
        slot.occupied = true;
        slot.gem.instanceId = 300;
        slot.gem.gemId = fireball.bindingId;
        slot.gem.socketCount = 5;
        std::uint64_t id = 301;
        for (auto& s : supports) {
            slot.gem.socketedGems.push_back(GemInstance{ .instanceId = id++, .gemId = std::move(s) });
        }
        return slot;
    };

    // 갈래 −30%, 관통한 뒤 −20%(PoE2 0.5 sup.Fork·sup.Pierce1, 계획 P2-2). 둘 다 받으면 곱한다.
    const auto forkPierce = ComputeNativeSpellAugment(makeSlot({ "sup.Fork", "sup.Pierce1" }), fireball, pack, nullptr, false, 1);
    POE_CHECK(forkPierce.valid);
    POE_CHECK(forkPierce.forkEnabled);
    POE_CHECK_NEAR(NativeShotDamageScale(forkPierce, false, false, false), 1.0, 1e-9);
    POE_CHECK_NEAR(NativeShotDamageScale(forkPierce, true, false, false), 0.70, 0.005);
    POE_CHECK_NEAR(NativeShotDamageScale(forkPierce, false, true, false), 0.80, 0.005);
    POE_CHECK_NEAR(NativeShotDamageScale(forkPierce, true, true, false), 0.56, 0.005);
    // 촉발 반복 배율이 없는 칸에서는 반복이어도 그대로
    POE_CHECK_NEAR(NativeShotDamageScale(forkPierce, false, false, true), 1.0, 1e-9);
    POE_CHECK(!NativeAreaSizeSupportIgnored(forkPierce));

    // 촉발: 반복 시전만 반복 피해 배율(×0.5)을 받는다. 메아리·첫 시전은 받지 않는다.
    const auto unleash = ComputeNativeSpellAugment(makeSlot({ "sup.Unleash" }), fireball, pack, nullptr, false, 1);
    POE_CHECK(unleash.valid);
    POE_CHECK(unleash.isSealedSkill);
    POE_CHECK_NEAR(NativeShotDamageScale(unleash, false, false, false), 1.0, 1e-9);
    POE_CHECK_NEAR(NativeShotDamageScale(unleash, false, false, true), unleash.repeatDamageMult, 1e-9);
    POE_CHECK_NEAR(unleash.repeatDamageMult, 0.5, 0.005);

    // 봉인 획득 간격은 주문의 기본 시전 시간의 200%다. 시전이 빨라지거나 느려져도 그대로다(원작 문구 "gain a Seal every 200% of cast time").
    POE_CHECK_NEAR(unleash.sealGainIntervalSec, fireball.baseChargeTime * 2.0, 1e-9);
    const auto sealAt = [&](std::string support, bool faster) {
        const auto aug = ComputeNativeSpellAugment(makeSlot({ "sup.Unleash", std::move(support) }), fireball, pack, nullptr, false, 1);
        POE_CHECK(aug.isSealedSkill);
        POE_CHECK(faster ? aug.castSpeedMult > unleash.castSpeedMult : aug.castSpeedMult < unleash.castSpeedMult);
        POE_CHECK_NEAR(aug.sealGainIntervalSec, unleash.sealGainIntervalSec, 1e-9);
    };
    sealAt("sup.RapidCasting1", true);
    sealAt("sup.SpellEcho", false);

    // 범위 크기 보조는 원본 주문 칸에서 적용 안 됨으로 알린다(메아리 범위 포함).
    const auto magnified = ComputeNativeSpellAugment(makeSlot({ "sup.MagnifiedArea1" }), fireball, pack, nullptr, false, 1);
    POE_CHECK(NativeAreaSizeSupportIgnored(magnified));
    const auto echo = ComputeNativeSpellAugment(makeSlot({ "sup.SpellEcho" }), fireball, pack, nullptr, false, 1);
    POE_CHECK(echo.echoCascades == 1u);
    POE_CHECK(NativeAreaSizeSupportIgnored(echo));

    // 계산이 없는 칸(바인딩 해석 실패 등)은 배율을 싣지 않는다.
    NativeSpellAugmentStats invalid{};
    POE_CHECK_NEAR(NativeShotDamageScale(invalid, true, true, true), 1.0, 1e-9);
    POE_CHECK(!NativeAreaSizeSupportIgnored(invalid));
}

namespace
{
    SkillSlot NativeMeleeSlot(const char* root, std::initializer_list<const char*> supports)
    {
        SkillSlot slot{ .occupied = true, .gem = { .instanceId = 1, .gemId = root, .socketCount = 5 } };
        std::uint64_t next = 2;
        for (const auto* id : supports)
            slot.gem.socketedGems.push_back({ .instanceId = next++, .gemId = id, .level = 1, .socketCount = 0 });
        return slot;
    }
}

POE_TEST("Native melee keeps pre-1.0 speed and physical effects without introducing new supports")
{
    const auto pack = LoadGen1Pack();
    for (const auto* id : { "attack:MeleeStrike", "attack:MeleeSlam" }) {
        const auto slot = NativeMeleeSlot(id, { "sup.HeavySwing", "sup.Rage3", "sup.AncestralCall2", "sup.Efficiency2" });
        const auto aug = ComputeNativeAttackAugment(slot, pack);
        POE_CHECK(aug.supportRows.size() == 4 && aug.supportRows.front().applied);
        for (std::size_t index = 1; index < 4; ++index) POE_CHECK(!aug.supportRows[index].applied);
        POE_CHECK_NEAR(aug.physicalDamageMult, 1.35, 1e-9);
        POE_CHECK_NEAR(aug.attackSpeedMult, 0.90, 1e-9);
        POE_CHECK(aug.costMult == 1 && !aug.supportDamage.ancestralStrikeIntervalSec && !aug.supportDamage.rageMeleeHit);
        POE_CHECK(ComputeNativeAttackAugment(slot, pack, 0).supportRows.empty());
    }
}

POE_TEST("Native strike waits for the primary, paired contact and enchantment without any sword skill")
{
    StrikeSplash swing(18, true);
    POE_CHECK(swing.Observe(11, 18));
    const auto launch = swing.Order();
    auto main = launch.WaitForAilments();
    POE_CHECK(launch.Tracked() && !launch.Ready());
    POE_CHECK(swing.Queue(11, 18) && !swing.Observe(12, 18));
    auto other = swing.Order().WaitForAilments();
    auto element = swing.Order().WaitForAilments();
    main.reset();
    POE_CHECK(!launch.Ready());
    other.reset();
    POE_CHECK(!launch.Ready() && !swing.Order().Ready());
    StrikeSplash next(18, true);
    auto separate = next.Order().WaitForAilments();
    element.reset();
    POE_CHECK(launch.Ready() && !next.Order().Ready());
    POE_CHECK(swing.Finish(false) && !swing.Finish(false));
    POE_CHECK(!swing.TakeSecondary(11) && !swing.TakeSecondary(12));
    POE_CHECK(!StrikeSplash(18).Order().Tracked() && !StrikeSplash(18, false).Order().Tracked());
}

POE_TEST("Native strike grants one pair per swing and does not spend a second source during Ancestral Cry")
{
    NativeStrikeBoost boost;
    POE_CHECK(!boost.Take(7, 0, 3, true));
    POE_CHECK(boost.Take(7, 1, 3, true));
    POE_CHECK(boost.Take(7, 1, 3, false));
    POE_CHECK_NEAR(boost.Remaining(7, 1), 3, 1e-8);
    POE_CHECK(boost.Remaining(8, 1) == 0 && boost.Remaining(7, 0) == 0 && boost.Remaining(7, 2) == 0);
    boost.gate.Advance(2.99);
    POE_CHECK_NEAR(boost.Remaining(7, 1), 0.01, 1e-8);
    POE_CHECK(!boost.Take(7, 1, 3, false));
    POE_CHECK(boost.Take(7, 1, 3, true));
    boost.gate.Advance(0.01);
    POE_CHECK(boost.Take(7, 1, 3, false));
    POE_CHECK(boost.Take(7, 2, 3, false));
    POE_CHECK(!boost.Take(7, 1, 3, false));  // swapping the two bound attacks does not refill either
    POE_CHECK(!boost.Take(7, 2, 3, false));
    POE_CHECK(boost.Take(8, 2, 3, false));
    POE_CHECK(!boost.Take(8, 3, 0, false));
    POE_CHECK(boost.Take(8, 3, 0, true));
    StrikeSplash swing(8);
    POE_CHECK(!swing.Observe(12, 7) && swing.Observe(12, 8));
    POE_CHECK(!swing.Observe(12, 8) && !swing.Observe(13, 8));
    POE_CHECK(!swing.Queue(13, 8) && swing.Queue(12, 8) && !swing.Queue(12, 8));
    POE_CHECK(!swing.Finish(true) && swing.Finish(false) && !swing.Finish(false));
    POE_CHECK(!swing.TakeSecondary(12) && !swing.TakeSecondary(13) && swing.TakeSecondary(14));
    static_assert(NativeStrikeBoost::echoCount == 2 && NativeStrikeBoost::echoDamage == 0.5);
}

POE_TEST("Only the matching second hand of a 1.0 simultaneous swing shares the native action")
{
    NativePair pair{ 42, 11 };
    POE_CHECK(pair.SharesMain(true, true, 42, 11, true));
    POE_CHECK(!pair.SharesMain(false, true, 42, 11, true));
    POE_CHECK(!pair.SharesMain(true, false, 42, 11, true));
    POE_CHECK(!pair.SharesMain(true, true, 41, 11, true));
    POE_CHECK(!pair.SharesMain(true, true, 42, 12, true));
    POE_CHECK(!pair.SharesMain(true, true, 42, 11, false));
    pair = {};
    POE_CHECK(!pair.SharesMain(true, true, 0, 0, true));
}

POE_TEST("Efficiency refunds only an observed power attack debit and bounds clipped stamina")
{
    NativePowerRefund refund;
    POE_CHECK(refund.AtContact(100, 60, 0.6, 0, true) == 0);
    refund.swing = true;
    POE_CHECK_NEAR(refund.AtContact(100, 60, 0.6, 0, true), 16, 1e-9);
    POE_CHECK(refund.AtContact(100, 60, 0.6, 0, false) == 0);
    POE_CHECK(refund.AtContact(60, 60, 0.6, 0, true) == 0);
    POE_CHECK(refund.AtContact(60, 59.9, 0.6, 0, true) == 0);
    POE_CHECK(refund.AtContact(35, 0, 0.6, 0, true) == 0);
    POE_CHECK(refund.AtContact(10, 0, 0.6, 40, true) == 0);
    POE_CHECK_NEAR(refund.AtContact(35, 0, 0.6, 40, true), 11, 1e-9);
    POE_CHECK(refund.AtContact(100, 60, 1.3, 40, true) == 0);
    POE_CHECK(refund.AtContact(100, 60, std::numeric_limits<double>::quiet_NaN(), 40, true) == 0);
}

// The development rules tests supply the generated 1.0 client pack.
void CheckDevNativeMelee(const SkyrimPoE::Core::DataPack& pack)
{
    auto strike = NativeMeleeSlot("attack:MeleeStrike", {});
    auto slam = NativeMeleeSlot("attack:MeleeSlam", {});
    for (const auto* zeroCost : { "attack:Bow", "attack:MeleeStrike" }) {
        const auto slot = NativeMeleeSlot(zeroCost, {});
        const auto check = GemTransaction::EvaluateSupportForSlot(slot, "sup.Efficiency2", pack, 1, true);
        POE_CHECK(!check.ok && !check.reason.empty());
        const auto saved = NativeMeleeSlot(zeroCost, { "sup.Efficiency2" });
        const auto result = ComputeNativeAttackAugment(saved, pack);
        POE_CHECK(result.supportRows.size() == 1 && !result.supportRows.front().applied);
        POE_CHECK(result.supportRows.front().reason == check.reason && result.supportDamage.finalCostFactor == 1);
    }
    POE_CHECK(GemTransaction::EvaluateSupportForSlot(slam, "sup.Efficiency2", pack, 1, true).ok);
    const auto ice = NativeMeleeSlot("gem.IceShot", {});
    POE_CHECK(GemTransaction::EvaluateSupportForSlot(ice, "sup.Efficiency2", pack, 1, true).ok);
    const auto paid = ComputeNativeAttackAugment(NativeMeleeSlot("gem.IceShot", { "sup.Efficiency2" }), pack);
    POE_CHECK(paid.supportRows.size() == 1 && paid.supportRows.front().applied);
    POE_CHECK_NEAR(paid.supportDamage.finalCostFactor, 0.6, 1e-9);
    POE_CHECK(GemTransaction::EvaluateSupportForSlot(strike, "sup.AncestralCall2", pack, 1, true).ok);
    POE_CHECK(!GemTransaction::EvaluateSupportForSlot(slam, "sup.AncestralCall2", pack, 1, true).ok);
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.AncestralCall2", { "Attack", "MeleeSingleTarget" }, nullptr, 1));
    POE_CHECK(!pack.CanSupportApplyToTypes("sup.AncestralCall2", { "Attack", "Melee" }, nullptr, 1));
    strike = NativeMeleeSlot("attack:MeleeStrike", { "sup.AncestralCall2", "sup.Rage3", "sup.Efficiency2" });
    slam = NativeMeleeSlot("attack:MeleeSlam", { "sup.AncestralCall2", "sup.Rage3", "sup.Efficiency2" });
    const auto hit = ComputeNativeAttackAugment(strike, pack);
    const auto power = ComputeNativeAttackAugment(slam, pack);
    POE_CHECK(hit.supportRows.size() == 3 && hit.supportRows[0].applied && hit.supportRows[1].applied &&
        !hit.supportRows[2].applied && !hit.supportRows[2].reason.empty());
    POE_CHECK(power.supportRows.size() == 3 && !power.supportRows[0].applied && power.supportRows[1].applied &&
        power.supportRows[2].applied);
    POE_CHECK(hit.supportDamage.ancestralStrikeIntervalSec == 3 && power.supportDamage.ancestralStrikeIntervalSec == 0);
    POE_CHECK_NEAR(hit.costMult, 1.2, 1e-9);
    POE_CHECK_NEAR(power.costMult, 0.6, 1e-9);
    const auto duplicate = ComputeNativeAttackAugment(NativeMeleeSlot("attack:MeleeSlam",
        { "sup.Rage3", "sup.Rage3", "sup.Efficiency2", "sup.Efficiency2" }), pack);
    POE_CHECK(duplicate.supportRows.size() == 4 && !duplicate.supportRows[1].applied && !duplicate.supportRows[3].applied);
    POE_CHECK(duplicate.supportDamage.rageMeleeHit == 5);
    POE_CHECK_NEAR(duplicate.costMult, 0.6, 1e-9);
    auto snap = std::make_unique<StatSnapshot>();
    snap->nativeHits.attackSpeedIncPct = 30;
    snap->nativeHits.meleeSpeedIncPct = 20;
    snap->rageParameters.maximum = 30;
    auto combined = NativeMeleeSlot("attack:MeleeStrike", { "sup.Rage3", "sup.RapidAttacks2" });
    auto speed = ComputeNativeAttackAugment(combined, pack);
    ApplyLinkedAttackBonuses(speed, combined, pack, *snap, true);
    POE_CHECK_NEAR(speed.attackSpeedMult * snap->nativeHits.AttackSpeedFactor(true), 1.80, 1e-9);
    for (auto slot : { strike, slam }) {
        auto base = ComputeNativeAttackAugment(slot, pack);
        POE_CHECK(base.supportDamage.rageMeleeHit == 5 && base.supportDamage.attackSpeedBelowMaxRagePct == 10);
        snap->rage = 29;
        auto below = base;
        ApplyLinkedAttackBonuses(below, slot, pack, *snap, true);
        POE_CHECK_NEAR(below.attackSpeedMult * snap->nativeHits.AttackSpeedFactor(true), 1.6, 1e-9);
        snap->rage = 30;
        ApplyLinkedAttackBonuses(base, slot, pack, *snap, true);
        POE_CHECK_NEAR(base.attackSpeedMult * snap->nativeHits.AttackSpeedFactor(true), 1.5, 1e-9);
        snap->exileLevel = 0;
        const auto blocked = ComputeNativeAttackAugment(slot, pack, 1, {}, snap.get());
        POE_CHECK(blocked.costMult == 1 && !blocked.supportDamage.rageMeleeHit && !blocked.supportDamage.ancestralStrikeIntervalSec);
        snap->exileLevel = 1;
        slot.gem.socketedGems[1].level = 2;
        const auto invalid = ComputeNativeAttackAugment(slot, pack, 1, {}, snap.get());
        POE_CHECK(!invalid.supportRows[1].applied && !invalid.supportDamage.rageMeleeHit);
    }
}
