#include "PCH.h"
#include "runtime/EquipmentSync.h"
#include "runtime/GridProvider.h"
#include "runtime/CraftingRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/Gen1CharmRuntime.h"
#include "runtime/ItemTracker.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/SaveLoad.h"

#include "core/ContentFeatures.h"
#include "core/Gen1DropForms.h"
#include "core/ItemAffixParser.h"
#include "core/ItemCrafting.h"
#include "core/SkillBuffs.h"

#include <atomic>
#include <mutex>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        const Core::ItemData* g_itemData = nullptr;
        const Core::Gen1ItemPack* g_gen1Items = nullptr;
        Core::CharmSystem* g_charmSystem = nullptr;
        std::atomic_bool g_dirty{ true };
        std::mutex g_gearMutex;
        EquippedStatsSnapshot g_equipment;
        std::array<EquippedSlotMeta, Core::kEquipSlotCount> g_meta{};

        bool IsGridCostumeAnchor(const RE::TESObjectARMO* armor)
        {
            const auto* file = armor->GetFile(0);
            return file && Core::Grid::IsCostumeAnchor(file->GetFilename(), armor->GetLocalFormID());
        }
    }

    void EquipmentSync::Initialize(const Core::ItemData* itemData, Core::CharmSystem* charmSystem,
        const Core::Gen1ItemPack* gen1Items)
    {
        g_itemData = itemData;
        g_gen1Items = gen1Items;
        g_charmSystem = charmSystem;
        g_dirty.store(true, std::memory_order_release);
    }

    const Core::Gen1ItemPack* EquipmentSync::Gen1Items() noexcept
    {
        return g_gen1Items;
    }

    std::optional<Core::EquipSlot> EquipmentSync::ClassifyArmorEquipSlot(const RE::TESObjectARMO* armor) noexcept
    {
        if (!armor || IsGridCostumeAnchor(armor)) {
            return std::nullopt;
        }
        using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
        const auto mask = armor->GetSlotMask();
        auto has = [&](Slot s) noexcept { return (mask & s) != Slot::kNone; };

        // 결정 156, 검수 M3: 다중 바디슬롯 장비는 최고 우선순위 단일 논리 칸 1곳에만 귀속,
        // 투구는 kLongHair(슬롯 41) 포함, 망토·배낭·장신구 등 추가 바디슬롯은 외형 전용으로 제외.
        if (has(Slot::kBody)) return Core::EquipSlot::Body;
        if (has(Slot::kHead) || has(Slot::kHair) || has(Slot::kCirclet) || has(Slot::kLongHair)) {
            return Core::EquipSlot::Helmet;
        }
        if (has(Slot::kHands)) return Core::EquipSlot::Gloves;
        if (has(Slot::kFeet)) return Core::EquipSlot::Boots;
        if (has(Slot::kShield)) return Core::EquipSlot::OffHand;
        if (has(Slot::kAmulet)) return Core::EquipSlot::Amulet;
        if (has(Slot::kRing) || (GridProvider::UsesEngineRings() && armor->HasKeywordID(0x0010CD09)))
            return Core::EquipSlot::Ring1;
        return std::nullopt;
    }

    Core::TokenSlotGroup EquipmentSync::EquipSlotToTokenGroup(Core::EquipSlot slot, bool isTwoHandedWeapon) noexcept
    {
        switch (slot) {
            case Core::EquipSlot::MainHand:
                return isTwoHandedWeapon ? Core::TokenSlotGroup::TwoHandOrRangedWeapon : Core::TokenSlotGroup::OneHandWeapon;
            case Core::EquipSlot::OffHand:
                return Core::TokenSlotGroup::Shield;
            case Core::EquipSlot::Helmet: return Core::TokenSlotGroup::Helmet;
            case Core::EquipSlot::Body:   return Core::TokenSlotGroup::Body;
            case Core::EquipSlot::Gloves: return Core::TokenSlotGroup::Gloves;
            case Core::EquipSlot::Boots:  return Core::TokenSlotGroup::Boots;
            case Core::EquipSlot::Amulet:
            case Core::EquipSlot::Ring1:
            case Core::EquipSlot::Ring2:
                return Core::TokenSlotGroup::Jewelry;
            case Core::EquipSlot::Belt:
                return Core::TokenSlotGroup::Belt;
            default:
                return Core::TokenSlotGroup::OneHandWeapon;
        }
    }

    Core::DefenseSubtype EquipmentSync::ClassifyDefenseSubtype(const RE::TESObjectARMO* armor) noexcept
    {
        if (!armor) {
            return Core::DefenseSubtype::None;
        }
        const auto slot = ClassifyArmorEquipSlot(armor);
        if (slot == Core::EquipSlot::Amulet || slot == Core::EquipSlot::Ring1) {
            return Core::DefenseSubtype::None;
        }
        switch (armor->GetArmorType()) {
            case RE::BGSBipedObjectForm::ArmorType::kHeavyArmor:
                return Core::DefenseSubtype::Armour;
            case RE::BGSBipedObjectForm::ArmorType::kLightArmor:
                return Core::DefenseSubtype::Evasion;
            default:
                return Core::DefenseSubtype::EnergyShield;
        }
    }

    std::string EquipmentSync::ClassifyWeaponTag(const RE::TESObjectWEAP* weapon)
    {
        if (!weapon) {
            return "OneHandSword";
        }
        switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kOneHandSword:  return "OneHandSword";
            case RE::WEAPON_TYPE::kOneHandDagger: return "Dagger";
            case RE::WEAPON_TYPE::kOneHandAxe:    return "OneHandAxe";
            case RE::WEAPON_TYPE::kOneHandMace:   return "OneHandMace";
            case RE::WEAPON_TYPE::kTwoHandSword:  return "TwoHandSword";
            case RE::WEAPON_TYPE::kTwoHandAxe:    return "TwoHandAxe";
            case RE::WEAPON_TYPE::kBow:           return "Bow";
            case RE::WEAPON_TYPE::kCrossbow:      return "Crossbow";
            case RE::WEAPON_TYPE::kStaff:         return "Staff";
            default:                              return "OneHandSword";
        }
    }

    Core::WeaponClassification EquipmentSync::ClassifyWeapon(const RE::TESObjectWEAP* weapon)
    {
        constexpr RE::FormID kWarhammerKeywordId = 0x0006D930;  // WeapTypeWarhammer
        if (!weapon) {
            return {};
        }
        static const auto* const warhammer = RE::TESForm::LookupByID<RE::BGSKeyword>(kWarhammerKeywordId);
        return { Core::ToSkyrimWeaponKind(static_cast<int>(weapon->GetWeaponType())), warhammer && weapon->HasKeyword(warhammer) };
    }

    Core::WeaponClassification EquipmentSync::ClassifyHeldWeapon(
        RE::PlayerCharacter* player, bool leftHand, RE::FormID* weaponFormId)
    {
        auto* form = player ? player->GetEquippedObject(leftHand) : nullptr;
        auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
        if (weaponFormId) {
            *weaponFormId = weapon ? weapon->GetFormID() : 0;
        }
        return weapon ? ClassifyWeapon(weapon)
                      : Core::WeaponClassification{ form ? Core::SkyrimWeaponKind::NotAWeapon : Core::SkyrimWeaponKind::HandToHand, false };
    }

    bool EquipmentSync::IsTwoHandedWeapon(const RE::TESObjectWEAP* weapon) noexcept
    {
        if (!weapon) {
            return false;
        }
        switch (weapon->GetWeaponType()) {
            case RE::WEAPON_TYPE::kTwoHandSword:
            case RE::WEAPON_TYPE::kTwoHandAxe:
            case RE::WEAPON_TYPE::kBow:
            case RE::WEAPON_TYPE::kCrossbow:
                return true;
            default:
                return false;
        }
    }

    std::optional<Core::Gen1EquipmentCategory> EquipmentSync::ClassifyGen1Equipment(
        const RE::TESBoundObject* baseObj)
    {
        if (!baseObj) {
            return std::nullopt;
        }
        if (const auto* weapon = baseObj->As<RE::TESObjectWEAP>()) {
            return Core::ClassifyGen1Equipment(Core::ToSkyrimWeaponKind(static_cast<int>(weapon->GetWeaponType())));
        }
        if (const auto* armor = baseObj->As<RE::TESObjectARMO>()) {
            if (const auto slot = ClassifyArmorEquipSlot(armor)) {
                return Core::ClassifyGen1Equipment(*slot, ClassifyDefenseSubtype(armor));
            }
        }
        if (baseObj->As<RE::TESObjectMISC>() &&
            Core::Gen1BeltBaseIdFromLocalFormId(FormIds::ResolveLocalFormIdIfOurs(baseObj->GetFormID()))) {
            return Core::Gen1EquipmentCategory{ Core::Gen1ItemFamily::Belt, std::nullopt };
        }
        if (baseObj->As<RE::TESObjectMISC>() &&
            Core::Gen1JewelBaseIdFromLocalFormId(FormIds::ResolveLocalFormIdIfOurs(baseObj->GetFormID()))) {
            return Core::Gen1EquipmentCategory{ Core::Gen1ItemFamily::Jewel, std::nullopt };
        }
        return std::nullopt;
    }

    double EquipmentSync::TemperHealth(const RE::ExtraDataList* extra) noexcept
    {
        const auto* health = extra ? extra->GetByType<RE::ExtraHealth>() : nullptr;
        return health ? health->health : 1.0;
    }

    Core::Gen1ArmourScale EquipmentSync::ArmourScale(const RE::TESBoundObject* baseObj, double temperHealth)
    {
        using enum Core::Gen1ItemFamily;
        // Skyrim.esm의 철과 데이드릭, 생가죽과 용비늘. 방어도를 바꾸는 모드에서도 자가 따라가도록 값은 그때그때 읽는다.
        struct Reference
        {
            Core::Gen1ItemFamily family;
            RE::FormID iron, daedric, hide, dragonscale;
        };
        static constexpr std::array kReferences{
            Reference{ Body, 0x00012E49, 0x0001396B, 0x00013911, 0x0001393E },
            Reference{ Helmet, 0x00012E4D, 0x0001396D, 0x00013913, 0x00013940 },
            Reference{ Gloves, 0x00012E46, 0x0001396C, 0x00013912, 0x0001393F },
            Reference{ Boots, 0x00012E4B, 0x0001396A, 0x00013910, 0x0001393D },
            Reference{ Shield, 0x00012EB6, 0x0001396E, 0x00013914, 0x00013941 },
        };
        const auto* armor = baseObj ? baseObj->As<RE::TESObjectARMO>() : nullptr;
        const auto category = armor ? ClassifyGen1Equipment(armor) : std::nullopt;
        if (!category || !category->defence) {
            return {};
        }
        const auto reference = std::ranges::find(kReferences, category->family, &Reference::family);
        if (reference == kReferences.end()) {
            return {};
        }
        // 마법 방어구의 방어도는 엔진이 불러올 때 원본 갑옷의 값으로 채운다(TESObjectARMO::InitItemImpl).
        const auto rating = [](RE::FormID id) {
            const auto* form = RE::TESForm::LookupByID<RE::TESObjectARMO>(id);
            return form ? static_cast<double>(form->armorRating) : std::numeric_limits<double>::quiet_NaN();
        };
        const bool heavy = *category->defence == Core::Gen1Defence::Heavy;
        return {
            .material = Core::Gen1ArmourMaterial(*category->defence, armor->armorRating,
                rating(heavy ? reference->iron : reference->hide), rating(heavy ? reference->daedric : reference->dragonscale)),
            .qualityPct = Core::TemperQualityPct(Core::kArmourTemperQualityPct, temperHealth)
        };
    }

    std::string EquipmentSync::EquipmentArt(RE::FormID baseFormId)
    {
        const auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(baseFormId);
        const auto category = ClassifyGen1Equipment(object);
        if (!category) {
            return {};
        }
        const auto* weapon = object->As<RE::TESObjectWEAP>();
        return Core::Gen1EquipmentArt(*category, weapon ? ClassifyWeapon(weapon) : Core::WeaponClassification{});
    }

    Core::EquippedSlotInput EquipmentSync::BuildSlotInput(
        RE::TESBoundObject* baseObj,
        const Core::PoEItemRecord* poeRecord,
        std::uint32_t exileLevel,
        const Core::ItemData& itemData)
    {
        Core::EquippedSlotInput out;
        if (!baseObj) {
            return out;
        }

        out.occupied = true;
        out.baseFormId = baseObj->GetFormID();
        out.isCrafted = (poeRecord != nullptr);
        out.rarity = poeRecord ? poeRecord->rarity : Core::ItemRarity::Normal;
        out.itemLevel = poeRecord ? poeRecord->itemLevel : std::clamp<std::uint32_t>(exileLevel, 1, Core::kMaxExileLevel);

        // C-17: 고유 아이템은 감정 시점 itemLevel이 아닌 고유 정의의 reqLevel 기준으로 요구치를 산정한다.
        const Core::UniqueDefinition* uniqueDef = (poeRecord && !poeRecord->uniqueId.empty())
            ? itemData.FindUnique(poeRecord->uniqueId)
            : nullptr;
        const std::uint32_t reqLookupLevel = uniqueDef ? std::max<std::uint32_t>(1, uniqueDef->reqLevel) : out.itemLevel;

        if (auto* weap = baseObj->As<RE::TESObjectWEAP>()) {
            out.isWeapon = true;
            out.isTwoHanded = IsTwoHandedWeapon(weap);
            const std::string wTag = (poeRecord && !poeRecord->weaponTag.empty())
                ? poeRecord->weaponTag
                : ClassifyWeaponTag(weap);
            const auto curve = itemData.LookupWeaponBase(wTag, reqLookupLevel);
            out.baseWeaponPhysMin = curve.physMin;
            out.baseWeaponPhysMax = curve.physMax;
            out.baseWeaponCritChancePct = curve.critChance;
            out.baseWeaponAttackRate = curve.attackRate;
            if (out.isCrafted) {
                out.reqLevel = uniqueDef ? uniqueDef->reqLevel : curve.reqLevel;
                out.reqStr = curve.reqStr;
                out.reqDex = curve.reqDex;
                out.reqInt = curve.reqInt;
            }
        } else if (auto* armor = baseObj->As<RE::TESObjectARMO>()) {
            out.isWeapon = false;
            const auto equipSlot = ClassifyArmorEquipSlot(armor);
            const auto sub = ClassifyDefenseSubtype(armor);
            if (equipSlot.has_value() && *equipSlot != Core::EquipSlot::Amulet && *equipSlot != Core::EquipSlot::Ring1) {
                const auto tokGroup = EquipSlotToTokenGroup(*equipSlot, false);
                const auto curve = itemData.LookupArmorBase(tokGroup, sub, reqLookupLevel);
                out.baseArmour = curve.baseArmour;
                out.baseEvasion = curve.baseEvasion;
                out.baseEnergyShield = curve.baseEnergyShield;
                out.baseBlockChance = curve.baseBlockChance;
                if (out.isCrafted) {
                    out.reqLevel = uniqueDef ? uniqueDef->reqLevel : curve.reqLevel;
                    out.reqStr = curve.reqStr;
                    out.reqDex = curve.reqDex;
                    out.reqInt = curve.reqInt;
                }
            } else if (uniqueDef && out.isCrafted) {
                out.reqLevel = uniqueDef->reqLevel;
            }
        } else if (auto* misc = baseObj->As<RE::TESObjectMISC>()) {
            out.isWeapon = false;
            const auto localId = FormIds::ResolveLocalFormIdIfOurs(misc->GetFormID());
            if (FormIds::IsBeltBaseLocalFormId(localId)) {
                if (const auto* beltDef = itemData.FindBeltByLocalFormId(localId)) {
                    if (out.isCrafted) {
                        out.reqLevel = uniqueDef ? uniqueDef->reqLevel : beltDef->reqLevel;
                    }
                }
            }
        }

        if (uniqueDef && out.isCrafted) {
            out.reqLevel = uniqueDef->reqLevel;
        }

        if (poeRecord && (!poeRecord->affixes.empty() || !poeRecord->implicitAffixes.empty() || !poeRecord->uniqueId.empty())) {
            out.stats = Core::ItemAffixParser::ParseItem(*poeRecord, itemData);
        }
        if (!Core::ActiveContentFeatures().equipmentStats || itemData.Generation() != 0) {
            // Legacy slot values apply to generation 0. Tree conditions still use the equipped weapon facts.
            out.reqLevel = out.reqStr = out.reqDex = out.reqInt = 0;
            out.baseArmour = out.baseEvasion = out.baseEnergyShield = out.baseBlockChance = 0.0;
            out.baseWeaponPhysMin = out.baseWeaponPhysMax = out.baseWeaponCritChancePct = out.baseWeaponAttackRate = 0.0;
            out.stats = {};
        }
        return out;
    }

    bool EquipmentSync::MatchesRangedEffects(RE::PlayerCharacter* player, RE::FormID weapon, const Core::WeaponLocalStats& local, Core::InventoryItemKey* matchedKey)
    {
        // Two copies can share the same Skyrim form but have different identified bases.
        // Read the worn instance before locking the published gear snapshot.
        auto* entry = player ? player->GetEquippedEntryData(false) : nullptr;
        if (!entry || !entry->object || entry->object->GetFormID() != weapon || !entry->extraLists) return false;
        for (auto* extra : *entry->extraLists) {
            if (!extra || !extra->HasType<RE::ExtraWorn>()) continue;
            const auto* uid = extra->GetByType<RE::ExtraUniqueID>();
            Core::InventoryItemKey key{};
            if (uid && uid->baseID == player->GetFormID() && uid->uniqueID)
                key = Core::InventoryItemKey{uid->baseID, uid->uniqueID};
            constexpr auto main = static_cast<std::size_t>(Core::EquipSlot::MainHand);
            std::scoped_lock lock(g_gearMutex);
            if (matchedKey) *matchedKey = key;
            return g_meta[main].occupied && g_meta[main].baseFormId == weapon && g_meta[main].key == key &&
                (key.IsValid() || !g_meta[main].gen1Record) &&
                g_equipment.gen1WeaponLocal[main] == local;
        }
        return false;
    }

    void EquipmentSync::MarkDirty() noexcept
    {
        GridProvider::Invalidate();
        g_dirty.store(true, std::memory_order_release);
    }

    void EquipmentSync::FlushIfDirty()
    {
        if (g_dirty.exchange(false, std::memory_order_acq_rel)) {
            RefreshFromPlayerNow();
        }
    }

    void EquipmentSync::RefreshFromPlayerNow()
    {
        g_dirty.store(false, std::memory_order_release);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_itemData || !g_itemData->IsLoaded()) {
            return;
        }

        const auto st = SaveLoad::GetStateCopy();
        const std::uint32_t exileLevel = std::clamp<std::uint32_t>(st.exileLevel, 1, Core::kMaxExileLevel);
        const RE::FormID playerId = player->GetFormID();

        const bool gen1 = g_gen1Items != nullptr;
        const bool equipmentStats = Core::ActiveContentFeatures().equipmentStats;
        EquippedStatsSnapshot nextEquipment;
        if (gen1) {
            nextEquipment.mainHand = ClassifyHeldWeapon(player, false);
            nextEquipment.offHandAxe = ClassifyHeldWeapon(player, true).IsAxe();
        }
        auto& nextGear = nextEquipment.slots;
        std::array<EquippedSlotMeta, Core::kEquipSlotCount> nextMeta{};
        bool mainHandBlocksOffHand = false;
        bool hasShieldInOffHand = false;
        auto rightKind = Core::SkyrimWeaponKind::NotAWeapon;
        const auto* rightObject = gen1 ? player->GetEquippedObject(false) : nullptr;
        const RE::ExtraDataList* rightExtra = nullptr;
        // 결정 384: 세대 1 주무기의 패시브 무기 종류는 PoE 베이스(추적 장비는 감정한 베이스, 아니면 레벨 곡선 베이스)를 따른다.
        std::optional<std::string> gen1MainWeaponTag, gen1OffWeaponTag;

        auto fillSlot = [&](Core::EquipSlot slot, RE::TESBoundObject* obj, RE::ExtraDataList* extra, bool isWeapon) {
            const auto idx = static_cast<std::size_t>(slot);
            if (nextMeta[idx].occupied) {
                return;  // 결정 156: 동일 논리 칸은 최초 일치 1개만 귀속
            }

            Core::InventoryItemKey key{};
            std::optional<Core::PoEItemRecord> poeRec;
            if (extra) {
                if (const auto* unique = extra->GetByType<RE::ExtraUniqueID>()) {
                    if (unique->baseID == playerId && unique->uniqueID != 0) {
                        key = Core::InventoryItemKey{ unique->baseID, unique->uniqueID };
                        if (!gen1) {
                            poeRec = ItemTracker::FindByKey(key);
                        }
                    }
                }
            }

            const Core::PoEItemRecord* recPtr = poeRec ? &(*poeRec) : nullptr;
            if (!gen1) {
                nextGear[idx] = BuildSlotInput(obj, recPtr, exileLevel, *g_itemData);
            }

            auto& m = nextMeta[idx];
            m.occupied = true;
            m.baseFormId = obj->GetFormID();
            m.key = key;
            m.displayName = obj->GetName() ? obj->GetName() : "";
            m.hasPoERecord = (recPtr != nullptr);
            if (recPtr) {
                m.record = *recPtr;
            }
            if (isWeapon) {
                auto* weap = obj->As<RE::TESObjectWEAP>();
                const bool twoH = IsTwoHandedWeapon(weap) ||
                    (gen1 && weap->GetWeaponType() == RE::WEAPON_TYPE::kStaff);
                m.slotGroup = twoH ? Core::TokenSlotGroup::TwoHandOrRangedWeapon : Core::TokenSlotGroup::OneHandWeapon;
                m.weaponTag = ClassifyWeaponTag(weap);
            } else if (auto* armor = obj->As<RE::TESObjectARMO>()) {
                m.slotGroup = EquipSlotToTokenGroup(slot, false);
                m.defenseSubtype = ClassifyDefenseSubtype(armor);
                m.isAmulet = (slot == Core::EquipSlot::Amulet);
            } else if (gen1 && slot == Core::EquipSlot::Belt) {
                m.slotGroup = Core::TokenSlotGroup::Belt;
            }

            if (gen1) {
                auto& input = nextGear[idx];
                input.occupied = true;
                input.baseFormId = m.baseFormId;
                input.isWeapon = isWeapon;
                input.isTwoHanded = isWeapon && m.slotGroup == Core::TokenSlotGroup::TwoHandOrRangedWeapon;
                input.itemLevel = exileLevel;
                input.baseWeaponAttackRate = 0.0;
                m.gen1Category = ClassifyGen1Equipment(obj);
                if (key.IsValid()) {
                    m.gen1Record = ItemTracker::FindGen1ByKey(key, m.baseFormId);
                }
                if (equipmentStats && m.gen1Category) {
                    const auto* record = m.gen1Record ? &*m.gen1Record : nullptr;
                    const double temper = TemperHealth(extra);
                    m.gen1ArmourScale = ArmourScale(obj, temper);
                    // Decide whether to apply requirements from the result; a missing pack base falls back to the curve.
                    if (const auto stats = Core::ComputeGen1ItemStats(*g_gen1Items, *m.gen1Category, exileLevel, record,
                            m.gen1ArmourScale)) {
                        Core::ApplyGen1EquipmentValues(input, *stats, record);
                        nextEquipment.gen1Passives[idx] = stats->global;
                        nextEquipment.gen1WeaponLocal[idx] = stats->local.weaponLocal;
                        nextEquipment.gen1WeaponLocal[idx].temperQualityPct = Core::TemperQualityPct(
                            stats->local.weaponLocal.maximumQualityBonus, isWeapon ? temper : 1.0);
                        if (isWeapon && slot == Core::EquipSlot::MainHand) {
                            gen1MainWeaponTag = Core::Gen1MeleeWeaponTag(*g_gen1Items, stats->baseId);
                        } else if (isWeapon && slot == Core::EquipSlot::OffHand) {
                            gen1OffWeaponTag = Core::Gen1MeleeWeaponTag(*g_gen1Items, stats->baseId);
                        }
                    }
                }
            }
        };

        const bool engineRings = GridProvider::UsesEngineRings();
        Core::Grid::RingSlots<std::pair<RE::TESObjectARMO*, RE::ExtraDataList*>> rings;
        // 검수 M3: GetInventoryChanges(true)에서 ExtraWorn / ExtraWornLeft를 직접 스캔해
        // 동일 베이스 폼 2개 보유 시에도 정확한 장착 개체(ExtraUniqueID)를 식별한다.
        if (auto* changes = player->GetInventoryChanges(true); changes && changes->entryList) {
            // 1패스: 주무기(ExtraWorn WEAP) 및 방어구·방패(ExtraWorn ARMO)
            for (auto* entry : *changes->entryList) {
                if (!entry || !entry->object || !entry->extraLists) {
                    continue;
                }
                auto* weap = entry->object->As<RE::TESObjectWEAP>();
                auto* armor = entry->object->As<RE::TESObjectARMO>();
                const auto armorSlot = ClassifyArmorEquipSlot(armor);
                if (!weap && !armorSlot) {
                    continue;
                }
                for (auto* extra : *entry->extraLists) {
                    if (!extra) continue;
                    if (weap) {
                        if (extra->HasType<RE::ExtraWorn>() &&
                            (!gen1 || rightObject == weap || !extra->HasType<RE::ExtraWornLeft>())) {
                            const auto mainIdx = static_cast<std::size_t>(Core::EquipSlot::MainHand);
                            if (gen1 && !nextMeta[mainIdx].occupied) {
                                rightKind = Core::ToSkyrimWeaponKind(static_cast<int>(weap->GetWeaponType()));
                                rightExtra = extra;
                            }
                            fillSlot(Core::EquipSlot::MainHand, weap, extra, true);
                        }
                    } else if (armor) {
                        if (engineRings && armorSlot == Core::EquipSlot::Ring1 &&
                            (extra->HasType<RE::ExtraWorn>() || extra->HasType<RE::ExtraWornLeft>())) {
                            const auto* uid = extra->GetByType<RE::ExtraUniqueID>();
                            rings.Add({armor->GetSlotMask().any(RE::BGSBipedObjectForm::BipedObjectSlot::kRing),
                                armor->GetFormID(), static_cast<std::uint16_t>(uid ? uid->uniqueID : 0)}, {armor, extra});
                            continue;
                        }
                        if (extra->HasType<RE::ExtraWorn>()) {
                            fillSlot(*armorSlot, armor, extra, false);
                            if (*armorSlot == Core::EquipSlot::OffHand) {
                                hasShieldInOffHand = true;
                            }
                        }
                    }
                }
            }

            // Gen1 distinguishes the tree's two-handed staff category from the physical Skyrim hands.
            if (gen1) {
                if (const auto* rightWeapon = rightObject ? rightObject->As<RE::TESObjectWEAP>() : nullptr) {
                    rightKind = Core::ToSkyrimWeaponKind(static_cast<int>(rightWeapon->GetWeaponType()));
                }
                mainHandBlocksOffHand = !Core::GetGen1HandLayout(rightKind,
                    Core::SkyrimWeaponKind::NotAWeapon, hasShieldInOffHand).keepOffHand;
            } else {
                mainHandBlocksOffHand = nextGear[static_cast<std::size_t>(Core::EquipSlot::MainHand)].isTwoHanded;
            }

            // 2패스: 왼손 무기(ExtraWornLeft WEAP). 왼손 지팡이만 있으면 주무기 칸에 기록한다.
            if (!mainHandBlocksOffHand && !hasShieldInOffHand) {
                for (auto* entry : *changes->entryList) {
                    if (!entry || !entry->object || !entry->extraLists) {
                        continue;
                    }
                    auto* weap = entry->object->As<RE::TESObjectWEAP>();
                    if (!weap) {
                        continue;
                    }
                    std::optional<Core::EquipSlot> leftSlot;
                    if (gen1) {
                        const auto leftKind = Core::ToSkyrimWeaponKind(static_cast<int>(weap->GetWeaponType()));
                        leftSlot = Core::GetGen1HandLayout(rightKind, leftKind, false).leftWeaponSlot;
                    } else if (!IsTwoHandedWeapon(weap)) {
                        leftSlot = Core::EquipSlot::OffHand;
                    }
                    if (!leftSlot) {
                        continue;
                    }
                    for (auto* extra : *entry->extraLists) {
                        if (extra && extra != rightExtra && extra->HasType<RE::ExtraWornLeft>()) {
                            fillSlot(*leftSlot, weap, extra, true);
                            break;
                        }
                    }
                }
            }
        }

        // 실제로 스카이림 양손을 점유하는 무기만 OffHand를 비운다(검수 M3).
        if (mainHandBlocksOffHand) {
            const auto offIdx = static_cast<std::size_t>(Core::EquipSlot::OffHand);
            nextGear[offIdx] = Core::EquippedSlotInput{};
            nextMeta[offIdx] = EquippedSlotMeta{};
            nextEquipment.gen1Passives[offIdx] = {};
            nextEquipment.gen1WeaponLocal[offIdx] = {};
        }

        // 5단계(결정 162): 가상 반지2(Ring2) — 플레이어 가방에 존재하고 Ring1과 동일 개체가 아닐 때만 귀속
        if (engineRings) {
            rings.Settle();
            for (std::size_t i = 0; i < rings.worn.size(); ++i) {
                if (!rings.worn[i]) continue;
                const auto [armor, extra] = rings.worn[i]->unit;
                fillSlot(i == 0 ? Core::EquipSlot::Ring1 : Core::EquipSlot::Ring2, armor, extra, false);
            }
        }
        bool clearVirtualRing2 = false;
        const auto features = Core::ActiveContentFeatures();
        if (!engineRings && (!gen1 || features.virtualSlots) && st.virtualRing2BaseFormId != 0 && st.virtualRing2Key.IsValid()) {
            auto* ringForm = RE::TESForm::LookupByID<RE::TESObjectARMO>(st.virtualRing2BaseFormId);
            const auto ring1Key = nextMeta[static_cast<std::size_t>(Core::EquipSlot::Ring1)].key;
            auto* extra = ringForm
                ? ItemTracker::FindExtraListByKey(player, ringForm, st.virtualRing2Key)
                : nullptr;
            const bool isRingArmor = ringForm && ClassifyArmorEquipSlot(ringForm) == Core::EquipSlot::Ring1;
            const bool sameAsRing1 = ring1Key.IsValid() && ring1Key == st.virtualRing2Key;
            const bool physicallyWorn = extra && (extra->HasType<RE::ExtraWorn>() || extra->HasType<RE::ExtraWornLeft>());
            const auto record = gen1 && extra ? ItemTracker::FindGen1ByKey(st.virtualRing2Key, st.virtualRing2BaseFormId)
                                              : std::nullopt;
            const auto* base = record ? g_gen1Items->FindBase(record->baseId) : nullptr;
            if (isRingArmor && extra && !sameAsRing1 && !physicallyWorn &&
                (!gen1 || (base && base->family == Core::Gen1ItemFamily::Ring))) {
                fillSlot(Core::EquipSlot::Ring2, ringForm, extra, false);
            } else {
                clearVirtualRing2 = true;
            }
        } else if ((!gen1 || features.virtualSlots) && (st.virtualRing2BaseFormId != 0 || st.virtualRing2Key.IsValid())) {
            clearVirtualRing2 = true;
        }

        // 5단계(결정 162): 가상 벨트(Belt) — 플레이어 가방에 존재하는 SkyrimPoE.esp 벨트 베이스만 귀속
        bool clearVirtualBelt = false;
        bool isStygianBelt = false;
        if (!gen1 && st.virtualBeltBaseFormId != 0) {
            auto* beltMisc = RE::TESForm::LookupByID<RE::TESObjectMISC>(st.virtualBeltBaseFormId);
            const auto beltLocalId = beltMisc ? FormIds::ResolveLocalFormIdIfOurs(beltMisc->GetFormID()) : 0;
            if (beltMisc && FormIds::IsBeltBaseLocalFormId(beltLocalId)) {
                RE::ExtraDataList* beltExtra = nullptr;
                bool presentInBag = false;
                if (st.virtualBeltKey.IsValid()) {
                    beltExtra = ItemTracker::FindExtraListByKey(player, beltMisc, st.virtualBeltKey);
                    presentInBag = (beltExtra != nullptr);
                } else {
                    const auto counts = player->GetInventoryCounts();
                    if (auto it = counts.find(beltMisc); it != counts.end() && it->second > 0) {
                        presentInBag = true;
                    }
                }
                if (presentInBag) {
                    const auto beltIdx = static_cast<std::size_t>(Core::EquipSlot::Belt);
                    std::optional<Core::PoEItemRecord> poeRec;
                    if (st.virtualBeltKey.IsValid()) {
                        poeRec = ItemTracker::FindByKey(st.virtualBeltKey);
                    }
                    const Core::PoEItemRecord* recPtr = poeRec ? &(*poeRec) : nullptr;
                    nextGear[beltIdx] = BuildSlotInput(beltMisc, recPtr, exileLevel, *g_itemData);
                    auto& m = nextMeta[beltIdx];
                    m.occupied = true;
                    m.baseFormId = beltMisc->GetFormID();
                    m.key = st.virtualBeltKey;
                    m.displayName = beltMisc->GetName() ? beltMisc->GetName() : "";
                    m.slotGroup = Core::TokenSlotGroup::Belt;
                    m.defenseSubtype = Core::DefenseSubtype::None;
                    m.hasPoERecord = (recPtr != nullptr);
                    if (recPtr) {
                        m.record = *recPtr;
                    }
                    if (const auto* beltDef = g_itemData->FindBeltByLocalFormId(beltLocalId)) {
                        isStygianBelt = beltDef->bonusCharmSlot;
                    }
                } else {
                    clearVirtualBelt = true;
                }
            } else {
                clearVirtualBelt = true;
            }
        } else if (!gen1 && st.virtualBeltKey.IsValid()) {
            clearVirtualBelt = true;
        }
        if (gen1 && features.virtualSlots && (st.virtualBeltBaseFormId != 0 || st.virtualBeltKey.IsValid())) {
            auto* belt = RE::TESForm::LookupByID<RE::TESObjectMISC>(st.virtualBeltBaseFormId);
            const auto baseId = belt ? Core::Gen1BeltBaseIdFromLocalFormId(
                FormIds::ResolveLocalFormIdIfOurs(belt->GetFormID())) : std::nullopt;
            auto* extra = baseId ? ItemTracker::FindExtraListByKey(player, belt, st.virtualBeltKey) : nullptr;
            const auto record = extra ? ItemTracker::FindGen1ByKey(st.virtualBeltKey, st.virtualBeltBaseFormId)
                                      : std::nullopt;
            if (record && record->baseId == *baseId && Core::ValidateGen1ItemAgainstPack(*g_gen1Items, *record)) {
                fillSlot(Core::EquipSlot::Belt, belt, extra, false);
            } else {
                clearVirtualBelt = true;
            }
        }

        if (clearVirtualRing2 || clearVirtualBelt) {
            SaveLoad::UpdateState([&](PersistentState& s) {
                if (clearVirtualRing2) {
                    s.virtualRing2Key = {};
                    s.virtualRing2BaseFormId = 0;
                }
                if (clearVirtualBelt) {
                    s.virtualBeltKey = {};
                    s.virtualBeltBaseFormId = 0;
                }
            });
        }

        const bool applyGearEffects = !MapDeviceRuntime::IsUninstallCleanupActive();
        const auto& gen1BeltRecord = nextMeta[static_cast<std::size_t>(Core::EquipSlot::Belt)].gen1Record;
        const auto gen1CharmSlots = gen1BeltRecord ? gen1BeltRecord->charmSlots : std::uint8_t{ 0 };
        // 5단계(결정 162): 장착 벨트에 따라 개방 참 슬롯 수(0~3)를 CharmSystem에 동기화
        if (!gen1 && applyGearEffects && g_charmSystem) {
            const auto& beltMeta = nextMeta[static_cast<std::size_t>(Core::EquipSlot::Belt)];
            const Core::PoEItemRecord* beltRecPtr = beltMeta.hasPoERecord ? &beltMeta.record : nullptr;
            const std::uint8_t unlocked = Core::ItemCrafting::ComputeBeltCharmSlots(
                beltMeta.occupied, beltRecPtr, isStygianBelt);
            g_charmSystem->SetUnlockedSlots(unlocked);
        }

        // 칸 메타의 태그(스카이림 폼 종류)는 세대 0 제작 UI가 그대로 쓰므로 두고, 스탯 엔진에 넘기는 주무기 태그만 바꾼다.
        nextEquipment.mainWeaponTag = gen1MainWeaponTag ? *gen1MainWeaponTag
                                                        : nextMeta[static_cast<std::size_t>(Core::EquipSlot::MainHand)].weaponTag;
        nextEquipment.offWeaponTag = gen1OffWeaponTag ? *gen1OffWeaponTag
                                                      : nextMeta[static_cast<std::size_t>(Core::EquipSlot::OffHand)].weaponTag;
        {
            std::scoped_lock lock(g_gearMutex);
            g_equipment = std::move(nextEquipment);
            g_meta = std::move(nextMeta);
        }

        // 검수 C5: 단일 조합 지점(SaveLoad::SyncStateToStatEngine)으로 전달
        if (applyGearEffects) {
            SaveLoad::SyncStateToStatEngine();
            // 보존 모드(플레이 불가)에서는 호신부 칸을 건드리지 않는다(가방 반환은 인벤토리를 바꿈).
            if (gen1 && ModState::AllowsGameplay()) {
                constexpr auto beltSlot = static_cast<std::size_t>(Core::EquipSlot::Belt);
                const auto snap = features.charms ? SaveLoad::RebuildStatSnapshot() : nullptr;
                // 칸이 있는 허리띠인데 스냅숏을 얻지 못했으면 요구치 판정을 못 하므로 지금 열린 칸을 그대로 둔다.
                if (snap && Gen1CharmRuntime::System()) Gen1CharmRuntime::System()->SetPassives(snap->passiveAilments);
                if (!(features.charms && gen1CharmSlots > 0 && !snap)) {
                    CraftingRuntime::SyncGen1CharmSlots(player,
                        snap && snap->gearSlotActive[beltSlot] ? gen1CharmSlots : std::uint8_t{ 0 });
                }
            }
        }
    }

    std::array<Core::EquippedSlotInput, Core::kEquipSlotCount> EquipmentSync::GetCurrentGearSnapshot()
    {
        std::scoped_lock lock(g_gearMutex);
        return g_equipment.slots;
    }

    std::array<Core::InventoryItemKey, 2> EquipmentSync::GetCurrentHandKeys()
    {
        std::scoped_lock lock(g_gearMutex);
        return { g_meta[static_cast<std::size_t>(Core::EquipSlot::MainHand)].key,
            g_meta[static_cast<std::size_t>(Core::EquipSlot::OffHand)].key };
    }

    EquippedStatsSnapshot EquipmentSync::GetCurrentEquipment()
    {
        std::scoped_lock lock(g_gearMutex);
        return g_equipment;
    }

    std::array<EquippedSlotMeta, Core::kEquipSlotCount> EquipmentSync::GetCurrentGearMeta()
    {
        std::scoped_lock lock(g_gearMutex);
        return g_meta;
    }

    void EquipmentSync::Clear()
    {
        {
            std::scoped_lock lock(g_gearMutex);
            g_equipment = {};
            g_meta = {};
        }
        g_dirty.store(true, std::memory_order_release);
    }
}
