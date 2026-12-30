#include "PCH.h"
#include "runtime/ItemDescribe.h"
#include "core/Gen1DropForms.h"
#include "core/SaveRecordFormat.h"
#include "core/UncutGems.h"
#include "runtime/FormIds.h"
#include "runtime/GemInventory.h"
#include "runtime/ItemTracker.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/CraftingRuntime.h"

namespace SkyrimPoE::Runtime
{
    using namespace Core::Grid;
    bool DescribeItem(InventoryTile& entry, const Core::Gen1ItemPack* items, const Core::DataPack* gems,
                      const Core::StatSnapshot& stat, const GearMeta& meta, Proof proof, std::string_view name,
                      bool buildTooltip, Core::ItemTooltip& tip)
    {
        auto& tile = entry.tile;
        auto* obj = entry.object;
        const Core::InventoryItemKey key{tile.key.owner, tile.key.uid};
        const bool lookupInstance = tile.key.uid && (proof == Proof::Grid || proof == Proof::Instance);
        const auto local = FormIds::ResolveLocalFormIdIfOurs(tile.key.base);
        if (buildTooltip) tip.name = name;
        tip.owned = tile.key.owner == Core::SaveRecord::kPlayerRefFormId;
        const auto currency =
            std::ranges::find(Core::CurrencyForms::kForms, local, &Core::CurrencyForms::CurrencyForm::localFormId);
        if (currency != Core::CurrencyForms::kForms.end()) {
            const auto* def = items->FindCurrency(currency->contentId);
            if (!def) return false;
            tile.contentId = def->id;
            tile.role = CurrencyRole(def->action);
            tip.currency = def->action;
        } else if (local == FormIds::kUniqueSealedToken) {
            tile.role = Role::Token;
            tip.uniqueToken = true;
        } else if (auto token = FormIds::DecodeSealedTokenLocalFormId(local)) {
            tile.role = Role::Token;
            tip.token = Core::ItemTooltip::Token{token->slotGroup, token->tier, token->rarity};
        } else if (auto form = Core::GemForms::FindPhysical(local)) {
            tile.contentId = Core::GemForms::InventoryId(1, *form);
            const auto* def = gems->FindGem(tile.contentId, 1);
            if (!def) return false;
            if (def->kind == Core::GemKind::Support) tile.role = Role::Support;
            if (lookupInstance && entry.unambiguous) {
                entry.skill = GemInventory::PeekTrackedBagGem(key);
                if (entry.skill && entry.skill->gemId != tile.contentId) entry.skill.reset();
            }
            if (!entry.skill) {
                tip.unknownInstance = proof == Proof::Unknown || proof == Proof::Instance;
                if (tile.key.uid) entry.unambiguous = false;
            } else {
                const auto& gem = *entry.skill;
                tile.instance = gem.instanceId;
                tip.gemLevel = gem.level;
                tip.gemQuality = gem.quality;
                if (def->kind != Core::GemKind::Support) {
                    tile.role = Role::Skill;
                    tile.overlay.count = std::min(gem.socketCount, static_cast<std::uint8_t>(kMaxBadges));
                    tip.socketCount = tile.overlay.count;
                    for (unsigned i = 0; i < tile.overlay.count && i < gem.socketedGems.size(); ++i) {
                        auto& badge = tile.overlay.badges[i];
                        const auto& child = gem.socketedGems[i];
                        badge.state = kBadgeFilled;
                        if (!buildTooltip) continue;
                        auto* icon = FormIds::Lookup<RE::TESObjectMISC>(Core::GemForms::ActiveForm(1, child.gemId));
                        if (icon) badge.iconId = icon->GetFormID();
                        if (icon && icon->GetName())
                            tip.socketedNames.emplace_back(icon->GetName());
                        else if (const auto* data = gems->FindGem(child.gemId, 1))
                            tip.socketedNames.emplace_back(data->name);
                        else if (auto native = NativeSpellRuntime::DescribeBindingId(child.gemId))
                            tip.socketedNames.emplace_back(native->displayName);
                    }
                }
            }
        } else if (auto uncut = Core::UncutGemSpecFromLocalFormId(local)) {
            tip.uncutLevel = uncut->level;
        } else if (auto id = Core::Gen1CharmIdFromLocalFormId(local)) {
            const auto* charm = items->FindCharm(*id);
            if (!charm) return false;
            tip.charm = charm;
        } else if (auto category = EquipmentSync::ClassifyGen1Equipment(obj)) {
            auto record = lookupInstance ? ItemTracker::FindGen1ByKey(key, tile.key.base) : std::nullopt;
            if (!record && (proof == Proof::Unknown || proof == Proof::Instance)) {
                tip.unknownInstance = true;
                return true;
            }
            if (!record && category->family == Core::Gen1ItemFamily::Jewel) {
                tile.role = Role::UnidentifiedJewel;
                tip.unidentifiedJewel = true;
            } else {
                tile.role = Role::Gear;
                if (record) tile.instance = EquipmentFingerprint(*record);
                if (!buildTooltip) return true;
                tip.tracked = record.has_value();
                const auto card = [&](double temperHealth) {
                    const auto scale = EquipmentSync::ArmourScale(obj, temperHealth);
                    return record ? Core::BuildGen1EquipmentPayload(*items, *record, scale)
                                  : Core::BuildGen1EquipmentPayload(*items, *category, stat.exileLevel, scale);
                };
                tip.equipment = card(entry.temper.low);
                if (entry.temper.high > entry.temper.low) tip.bestTempered = card(entry.temper.high);
                if (!tip.equipment) tip.untrackedEquipment = !record;
                if (tip.equipment) {
                    const auto& req = tip.equipment->at(record ? "requirements" : "craftRequirements");
                    tip.requirementsMet = stat.exileLevel >= req.value("level", 0u) &&
                                          stat.str >= req.value("str", 0u) && stat.dex >= req.value("dex", 0u) &&
                                          stat.intel >= req.value("int", 0u);
                }
                if (record) {
                    if (!tip.equipment) return false;
                    for (std::size_t i = 0; i < meta.size(); ++i) {
                        if (meta[i].occupied && meta[i].key == key && meta[i].baseFormId == tile.key.base)
                            tip.requirementsMet = !stat.gearSlotReqFailed[i];
                    }
                    tile.overlay.count = 1;
                    tile.overlay.badges[0].tintRGBA =
                        Core::ItemRarityColor(tip.equipment->at("rarity").get<std::string>());
                    if (category->family == Core::Gen1ItemFamily::Belt) tip.charmSlots = record->charmSlots;
                }
            }
        } else
            return false;
        return true;
    }
}
