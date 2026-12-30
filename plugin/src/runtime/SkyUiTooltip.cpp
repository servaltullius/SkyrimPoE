#include "PCH.h"
#include "runtime/SkyUiTooltip.h"
#include "core/StatEngine.h"
#include "core/GemForms.h"
#include "core/GemHelp.h"
#include "runtime/ItemDescribe.h"
#include "runtime/ItemTracker.h"
#include "runtime/FormIds.h"
#include "runtime/SaveLoad.h"
#include "runtime/UserSettingsStore.h"
#include "runtime/ModState.h"
#include "runtime/MapDeviceRuntime.h"

namespace SkyrimPoE::Runtime::SkyUiTooltip
{
    namespace
    {
        const Core::Gen1ItemPack* items{};
        const Core::DataPack* gems{};
        Core::StatEngine* stats{};
        using json = nlohmann::json;
    }

    void SetSources(const Core::Gen1ItemPack* i, const Core::DataPack* g, Core::StatEngine* engine)
    {
        items = i;
        gems = g;
        stats = engine;
    }

    std::string GearKey()
    {
        return UserSettingsStore::KeyLabel(Core::PanelAction::Gear);
    }

    bool CanShow()
    {
        return ModState::AllowsGameplay() && !MapDeviceRuntime::IsUninstallCleanupActive() &&
               !SaveLoad::HasPendingGen1Equipment() && SaveLoad::WorldGemGeneration() == 1;
    }

    Core::SkyTooltip::CardContent DescribeSelection(const TooltipProbe::Sample& sample)
    {
        using namespace Core::SkyTooltip;
        using enum Core::TooltipLineKind;
        const auto& data = sample.data;
        if (!sample.ready || !sample.selected || sample.modal || !items || !gems || !stats ||
            !CanShow())
            return {};
        const bool hasEntry = data.at("hasEntry");
        if (hasEntry && data.at("marker").at("match") != true) return {};
        const auto& selected = data.at("row");
        const auto base = selected.at("form").get<RE::FormID>();
        auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(base);
        const auto holder = selected.at("holder").get<RE::FormID>();
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto stat = stats->GetSnapshot();
        if (!object || !player || !stat) return {};
        const bool owned = holder == player->GetFormID();
        const auto name = data.at("selectedEntry").at("text").is_string()
                              ? data.at("selectedEntry").at("text").get<std::string>()
                              : selected.at("name").get<std::string>();
        const auto menu = data.at("menu").get<std::string>();
        const bool verified = InstanceMenu(menu, hasEntry, data.at("searching"));
        // The row snapshot includes the selected ledger records, worn/quest flags and holder.
        // A stat rebuild can change the requirement color without changing any row text.
        static json previousKey;
        static CardContent previousCard;
        json key{data.at("world"), data.at("menuEpoch"), selected, name, verified, stat->version};
        if (key == previousKey) return previousCard;
        previousKey = std::move(key);
        const auto* gem = Core::GemForms::FindPhysical(FormIds::ResolveLocalFormIdIfOurs(base));
        if (gem && gem->status == Core::GemForms::GemFormStatus::RetiringInGeneration1) {
            previousCard = {RetiredGemContent(name, *gem)};
            return previousCard;
        }
        const auto category = gem ? std::nullopt : EquipmentSync::ClassifyGen1Equipment(object);
        const bool jewel = category && category->family == Core::Gen1ItemFamily::Jewel;
        std::vector<Extra> extras;
        bool worn = false;
        for (const auto& extra : selected.at("extras")) {
            const auto uid = extra.at("uid").get<std::uint16_t>();
            const bool hasLedger = uid && extra.contains("ledger");
            const bool trackedGear = hasLedger && !extra.at("ledger").at("itemTracker").is_null();
            const bool trackedGem = hasLedger && !extra.at("ledger").at("gemInventory").is_null();
            bool baseMatches = extra.value("baseMatches", true);
            if (jewel && trackedGem) {
                // The snapshot's base check follows the gem when both ledgers have this UID.
                baseMatches = trackedGear || !ItemTracker::FindGen1ByKey({holder, uid});
            }
            extras.push_back({uid, extra.at("baseID"), extra.at("count"), trackedGear || (!jewel && trackedGem),
                              baseMatches});
            worn |= extra.at("worn") == true || extra.at("wornLeft") == true;
        }
        const auto count = selected.at("count").get<int>();
        const auto row = jewel ? ResolveJewelTooltipRow(count, holder, verified, extras)
                               : ResolveTooltipRow(count, holder, verified, extras, gem || category.has_value());
        const auto meta = EquipmentSync::GetCurrentGearMeta();
        const auto temper = [&](std::uint16_t uid, Proof proof) {
            std::optional<TemperRange> found;
            int listed = 0;
            for (const auto& extra : selected.at("extras")) {
                const auto extraUid = extra.at("uid").get<std::uint16_t>();
                listed += std::max(1, extra.at("count").get<int>());
                const bool wanted = proof == Proof::Instance ? extraUid == uid : !std::ranges::contains(row.tracked, extraUid);
                if (wanted) TemperRange::Include(found, extra.at("temperHealth").get<double>());
            }
            if (proof != Proof::Instance && count > listed) TemperRange::Include(found, 1.0);
            return found.value_or(TemperRange{});
        };
        const auto describe = [&](std::uint16_t uid, Proof proof) {
            InventoryTile tile{{}, object, proof == Proof::Instance, {}, temper(uid, proof)};
            tile.tile.key = {holder, base, uid};
            Core::ItemTooltip item;
            if (!DescribeItem(tile, items, gems, *stat, meta, proof, name, true, item)) return Core::TooltipContent{};
            Core::TooltipContent lines;
            if (gem) {
                const auto* def = row.kind != RowKind::Multiple && !item.unknownInstance
                                      ? gems->FindGem(tile.tile.contentId, 1)
                                      : nullptr;
                const auto level = DisplayGemLevel(item.gemLevel);
                const auto description = def ? Core::BuildGemHelpText(*def, level, item.gemQuality) : std::string{};
                const auto reason = def ? Core::GemForms::UseReasonText(
                    Core::GemForms::ClassifyUse(1, tile.tile.contentId).reason) : std::string_view{};
                lines = GemContent(item, row.kind, def ? def->kind : Core::GemKind::Unknown, description, reason);
            } else {
                lines = Core::BuildItemTooltipContent(item, owned && !worn && selected.at("quest") == false);
            }
            if (item.unknownInstance) return lines;
            if (gem || item.uncutLevel || item.equipment || item.untrackedEquipment || item.unidentifiedJewel)
                AppendFooter(lines, holder, owned, gem || item.uncutLevel, false, GearKey());
            if (item.equipment && row.kind != RowKind::Multiple && !lines.empty()) {
                lines.front().text = name;
                lines.insert(lines.begin() + 1, {item.equipment->at("name").get<std::string>(), 0, 0, false, Meta});
            }
            return lines;
        };
        if (row.kind != RowKind::Multiple) {
            previousCard = {row.kind == RowKind::Single
                                ? describe(row.tracked.front(), Proof::Instance)
                                : describe(0, row.kind == RowKind::Unknown ? Proof::Unknown : Proof::Type)};
            return previousCard;
        }
        if (describe(0, Proof::Type).empty()) {
            previousCard = {};
            return {};
        }
        std::vector<Core::TooltipContent> examples;
        for (const auto uid : row.tracked) {
            if (examples.size() == kMaxExamples) break;
            auto example = describe(uid, Proof::Instance);
            if (!example.empty()) examples.push_back(std::move(example));
        }
        previousCard = MultipleContent(row, name, examples, holder, owned, gem != nullptr);
        return previousCard;
    }

    Core::SkyTooltip::Geometry Geometry(const TooltipProbe::Sample& sample)
    {
        const auto& size = sample.data.at("viewport").at("backbuffer");
        Core::SkyTooltip::Geometry g{size[0], size[1], sample.rectangles[0], sample.rectangles[1],
                                     sample.rectangles[2]};
        const auto& cursor = sample.data.at("cursor");
        if (sample.data.at("isMouseDrivenNav") == true && cursor.is_object() && cursor.value("overRow", false)) {
            g.cursor = {cursor.at("pixels")[0].get<double>(), cursor.at("pixels")[1].get<double>()};
        }
        return g;
    }

    nlohmann::json PageLines(const Core::TooltipContent& lines)
    {
        auto result = json::array();
        for (const auto& line : lines)
            result.push_back({{"text", line.text},
                              {"color", line.rgba},
                              {"indent", line.indent},
                              {"separator", line.separatorBefore},
                              {"kind", static_cast<int>(line.kind)}});
        return result;
    }
}
