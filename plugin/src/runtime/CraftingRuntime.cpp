#include "PCH.h"
#include "runtime/CraftingRuntime.h"
#include "runtime/GridProvider.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FormIds.h"
#include "runtime/GemInventory.h"
#include "runtime/Gen1CharmRuntime.h"
#include "runtime/ItemDisplayNameRuntime.h"
#include "runtime/ItemTracker.h"
#include "runtime/SaveLoad.h"
#include "runtime/UniqueIdUtil.h"

#include "core/ContentFeatures.h"
#include "core/Config.h"
#include "core/Gen1Currency.h"
#include "core/Gen1DropForms.h"
#include "core/Gen1ItemRoll.h"
#include "core/ItemCrafting.h"
#include "core/MapSystem.h"
#include "core/NativeBinding.h"
#include "core/PassiveTree.h"
#include "core/RulesPack.h"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <mutex>
#include <random>
#include <unordered_set>
#include <utility>
#include <variant>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        const Core::ItemData* g_itemData = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::PassiveTreeData* g_treeData = nullptr;
        const Core::Config* g_config = nullptr;
        const Core::Gen1ItemPack* g_gen1ItemPack = nullptr;
        Core::CharmSystem* g_charmSystem = nullptr;
        Core::StatEngine* g_statEngine = nullptr;

        std::mutex g_rngMutex;
        std::mt19937_64 g_rng{ std::random_device{}() };
        std::atomic<std::uint64_t> g_jewelSocketGateRejections{ 0 };

        namespace JewelText
        {
            constexpr char unidentified[] = "미감정 주얼입니다. 먼저 감정하세요.";
            constexpr char plainOnly[] = "주얼 실물이 가방에 남았지만 추적에 실패해 어픽스가 사라졌습니다.";
            constexpr char unavailable[] = "주얼의 실물과 기록을 함께 반환할 수 없습니다.";
            constexpr char createFailed[] = "주얼 개체를 만들 수 없습니다.";
            constexpr char returned[] = "패시브 주얼을 가방으로 회수했습니다.";
            constexpr char missingTree[] = "세대 1 주얼과 트리가 필요합니다.";
            constexpr char allocateFirst[] = "장착할 수 있는 주얼 소켓을 먼저 할당해야 합니다.";
            constexpr char missingInstance[] = "가방에서 해당 주얼 개체를 찾지 못했습니다.";
            constexpr char phylactery[] = "성물함에는 고유 등급이 아닌 기본 주얼만 장착할 수 있습니다.";
            constexpr char full[] = "주얼 소켓 기록이 가득 찼습니다.";
            constexpr char uncertainRemoval[] = "주얼 수량과 추적 번호로 차감 결과를 확인할 수 없습니다.";
            constexpr char removeFailed[] = "가방에서 주얼을 차감하지 못했습니다.";
            constexpr char equipped[] = "패시브 주얼을 소켓에 장착했습니다.";
        }

        Core::JewelRemoval RemoveBagJewel(RE::PlayerCharacter* player, RE::TESBoundObject* form, Core::InventoryItemKey key)
        {
            auto* extra = ItemTracker::FindExtraListByKey(player, form, key);
            if (!extra || extra->GetCount() != 1) return Core::JewelRemoval::Uncertain;
            const auto before = player->GetItemCount(form);
            player->RemoveItem(form, 1, RE::ITEM_REMOVE_REASON::kRemove, extra, nullptr);
            const auto after = player->GetItemCount(form);
            const auto* remaining = ItemTracker::FindExtraListByKey(player, form, key);
            const auto removal = Core::CheckJewelRemoval(before, after,
                remaining ? std::optional(remaining->GetCount()) : std::nullopt);
            if (removal == Core::JewelRemoval::Removed) {
                ItemTracker::RemoveByKey(key);
            } else if (before != after || removal == Core::JewelRemoval::Uncertain) {
                SKSE::log::warn("CraftingRuntime: unconfirmed removal of jewel {:08X}:{:04X}, count {} -> {}, key present {}.",
                    form->GetFormID(), key.uniqueId, before, after, remaining != nullptr);
            }
            return removal;
        }

        // houseCARL 대조 완료 Skyrim.esm 안전 플레이 가능 베이스 장비 풀 (5티어 × 8부위군)
        // 모든 FormID는 Skyrim.esm에서 직접 검증된 비퀘스트 일반 장비임.
        struct TierBasePool
        {
            std::array<std::vector<RE::FormID>, 5> byTier;
        };

        const TierBasePool& GetVanillaPool(Core::TokenSlotGroup group)
        {
            static const TierBasePool kOneHand{{{
                { 0x00012EB7, 0x00013790, 0x00013982, 0x0001397E },  // T1: Iron Sword/WarAxe/Mace/Dagger
                { 0x00013989, 0x00013983, 0x00013988, 0x00013986 },  // T2: Steel
                { 0x00013999, 0x00013993, 0x00013998, 0x00013996 },  // T3: Dwarven
                { 0x000139A9, 0x000139A3, 0x000139A8, 0x000139A6 },  // T4: Glass
                { 0x000139B9, 0x000139B3, 0x000139B8, 0x000139B6 },  // T5: Daedric
            }}};
            static const TierBasePool kTwoHand{{{
                { 0x0001359D, 0x00013985 },  // T1: Iron Greatsword, Hunting Bow
                { 0x00013987, 0x00013841 },  // T2: Steel Greatsword, Imperial Bow
                { 0x00013997, 0x00013995 },  // T3: Dwarven Greatsword, Dwarven Bow
                { 0x000139A7, 0x000139A5 },  // T4: Glass Greatsword, Glass Bow
                { 0x000139B7, 0x000139B5 },  // T5: Daedric Greatsword, Daedric Bow
            }}};
            static const TierBasePool kShield{{{
                { 0x00012EB6, 0x00013914 },  // T1: Iron / Hide Shield
                { 0x00013955, 0x0001391E },  // T2: Steel / Elven Shield
                { 0x00013950, 0x0001391E },  // T3: Dwarven / Elven Shield
                { 0x00013946, 0x0001393C },  // T4: Orcish / Glass Shield
                { 0x00013964, 0x0001393C },  // T5: Ebony / Glass Shield
            }}};
            static const TierBasePool kHelmet{{{
                { 0x00012E4D, 0x00013913, 0x000D3DE8 },  // T1: Iron / Hide / College Hood
                { 0x00013922, 0x0010D6A6, 0x00012E4D },  // T2: Leather / College Hood V1 / Iron
                { 0x0001394F, 0x0001391D, 0x0010D6A7 },  // T3: Dwarven / Elven / College Hood V2
                { 0x00013959, 0x0001B3A1, 0x0010D6A7 },  // T4: Orcish / Scaled / Hood
                { 0x00013963, 0x0001393B, 0x0010D6A7 },  // T5: Ebony / Glass / Hood
            }}};
            static const TierBasePool kBody{{{
                { 0x00012E49, 0x00013911, 0x000D3DEA },  // T1: Iron / Hide / College Robes Common
                { 0x00013952, 0x0003619E, 0x000D3DE9 },  // T2: Steel / Leather / Apprentice Robes
                { 0x0001394D, 0x000896A3, 0x0010D691 },  // T3: Dwarven / Elven / Apprentice V1
                { 0x00013957, 0x0001B3A3, 0x0010D6A4 },  // T4: Orcish / Scaled / Apprentice V2
                { 0x00013961, 0x00013939, 0x0010D6A5 },  // T5: Ebony / Glass / Common V1
            }}};
            static const TierBasePool kGloves{{{
                { 0x00012E46, 0x00013912, 0x000261C1 },  // T1: Iron / Hide / Farm Gloves
                { 0x00013921, 0x00065BB3, 0x00012E46 },  // T2: Leather / Thalmor Gloves / Iron
                { 0x0001394E, 0x0001391C, 0x00065BB3 },  // T3: Dwarven / Elven / Thalmor
                { 0x00013958, 0x0001B3A0, 0x00065B9D },  // T4: Orcish / Scaled / Psijic Gloves
                { 0x00013962, 0x0001393A, 0x00065B9D },  // T5: Ebony / Glass / Psijic Gloves
            }}};
            static const TierBasePool kBoots{{{
                { 0x00012E4B, 0x00013910, 0x0010E2CE },  // T1: Iron / Hide / College Boots Common
                { 0x00013920, 0x0010E2DC, 0x00012E4B },  // T2: Leather / College Boots Apprentice
                { 0x0001394C, 0x0001391A, 0x0010E2DC },  // T3: Dwarven / Elven / College Boots
                { 0x00013956, 0x0001B39F, 0x0010E2DC },  // T4: Orcish / Scaled / College Boots
                { 0x00013960, 0x00013938, 0x0010E2DC },  // T5: Ebony / Glass / College Boots
            }}};
            static const TierBasePool kJewelry{{{
                { 0x0003B97C, 0x0009171B },              // T1: Silver Ring / Silver Necklace
                { 0x0001CF2B, 0x000877D5 },              // T2: Gold Ring / Gold Necklace
                { 0x000877CA, 0x000877DC },              // T3: Gold Emerald Ring / Gold Ruby Necklace
                { 0x000877C9, 0x000877F1 },              // T4: Gold Diamond Ring / Gold Diamond Necklace
                { 0x000877C9, 0x000877F1 },              // T5: Gold Diamond Ring / Gold Diamond Necklace
            }}};

            switch (group) {
                case Core::TokenSlotGroup::OneHandWeapon:         return kOneHand;
                case Core::TokenSlotGroup::TwoHandOrRangedWeapon: return kTwoHand;
                case Core::TokenSlotGroup::Shield:                return kShield;
                case Core::TokenSlotGroup::Helmet:                return kHelmet;
                case Core::TokenSlotGroup::Body:                  return kBody;
                case Core::TokenSlotGroup::Gloves:                return kGloves;
                case Core::TokenSlotGroup::Boots:                 return kBoots;
                case Core::TokenSlotGroup::Jewelry:               return kJewelry;
                default:                                          return kOneHand;
            }
        }

        // 주의: TESObjectARMO는 TESForm::GetPlayable()을 오버라이드하지 않으며,
        // TESForm::GetPlayable()은 ((formFlags >> 2) & 1) == kNonPlayable을 그대로 반환한다(반전됨).
        // 따라서 방어구/장신구 플레이 가능 여부는 반드시 formFlags & kNonPlayable == 0 으로 직접 판정한다.
        [[nodiscard]] bool IsArmorPlayable(const RE::TESObjectARMO* armor) noexcept
        {
            return armor && ((armor->formFlags & RE::TESObjectARMO::RecordFlags::kNonPlayable) == 0);
        }

        [[nodiscard]] std::int32_t CountBoundObjectInInventory(RE::TESObjectREFR* owner, RE::TESBoundObject* obj)
        {
            if (!owner || !obj) {
                return 0;
            }
            const auto counts = owner->GetInventoryCounts([obj](RE::TESBoundObject& candidate) {
                return &candidate == obj;
            });
            const auto it = counts.find(obj);
            return (it != counts.end()) ? it->second : 0;
        }

        [[nodiscard]] RE::TESObjectMISC* LookupGen1CurrencyForm(std::string_view currencyId)
        {
            const auto localId = Core::Gen1CurrencyLocalFormId(currencyId);
            return localId ? FormIds::Lookup<RE::TESObjectMISC>(*localId) : nullptr;
        }

        [[nodiscard]] RE::TESObjectMISC* LookupGen1WisdomForm()
        {
            return LookupGen1CurrencyForm("currency.Wisdom");
        }

        [[nodiscard]] bool IsWornExtra(const RE::ExtraDataList* extra)
        {
            return extra && (extra->HasType<RE::ExtraWorn>() || extra->HasType<RE::ExtraWornLeft>());
        }

        // 퀘스트 물건 여부는 인벤토리 항목 단위다(별칭이 붙은 개체가 하나라도 있으면 그 폼 항목 전체가 퀘스트 물건).
        [[nodiscard]] bool IsQuestObjectInInventory(RE::TESObjectREFR* owner, const RE::TESBoundObject* obj)
        {
            auto* changes = owner ? owner->GetInventoryChanges(true) : nullptr;
            if (!changes || !changes->entryList) {
                return false;
            }
            for (auto* entry : *changes->entryList) {
                if (entry && entry->object == obj) {
                    return entry->IsQuestObject();
                }
            }
            return false;
        }

        // 검수 C1: 후보 수량을 정확히 집계해 추적 희귀 장비 오삭제를 차단한다.
        struct UntrackedSearchResult
        {
            std::int32_t untrackedTotal = 0;
            RE::ExtraDataList* wornUntracked = nullptr;
            RE::ExtraDataList* bagUntracked = nullptr;
            RE::ExtraDataList* mainHandUntracked = nullptr;
            RE::ExtraDataList* offHandUntracked = nullptr;
            bool hasPlainStack = false;
        };

        [[nodiscard]] UntrackedSearchResult InspectUntrackedItems(RE::TESObjectREFR* owner, RE::TESBoundObject* obj,
            bool useGen1PanelUidRule = false)
        {
            UntrackedSearchResult out;
            if (!owner || !obj) {
                return out;
            }
            const std::int32_t totalOwned = CountBoundObjectInInventory(owner, obj);
            if (totalOwned <= 0) {
                return out;
            }
            std::int32_t excludedCount = 0;
            std::int32_t extraListTotal = 0;
            if (auto* changes = owner->GetInventoryChanges(true); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (!entry || entry->object != obj || !entry->extraLists) continue;
                    for (auto* extra : *entry->extraLists) {
                        if (!extra) continue;
                        const std::int32_t cnt = std::max<std::int32_t>(1, extra->GetCount());
                        extraListTotal += cnt;
                        bool candidate;
                        if (useGen1PanelUidRule) {
                            const auto* unique = extra->GetByType<RE::ExtraUniqueID>();
                            const auto uid = unique ? unique->uniqueID : std::uint16_t{0};
                            const bool ownedByPlayer = unique && unique->baseID == owner->GetFormID();
                            const bool tracked = uid != 0 && !ownedByPlayer && UniqueIdUtil::IsTrackedExtraList(extra);
                            candidate = Core::IsGen1CurrencyUidZeroCandidate(uid, ownedByPlayer, tracked);
                        } else {
                            candidate = !extra->HasType<RE::ExtraUniqueID>();
                        }
                        if (!candidate) {
                            excludedCount += cnt;
                        } else {
                            const bool mainHand = extra->HasType<RE::ExtraWorn>();
                            const bool offHand = extra->HasType<RE::ExtraWornLeft>();
                            const bool worn = mainHand || offHand;
                            if (mainHand && !out.mainHandUntracked) out.mainHandUntracked = extra;
                            if (offHand && !out.offHandUntracked) out.offHandUntracked = extra;
                            if (worn && !out.wornUntracked) {
                                out.wornUntracked = extra;
                            } else if (!worn && !out.bagUntracked) {
                                out.bagUntracked = extra;
                            }
                        }
                    }
                }
            }
            out.untrackedTotal = std::max<std::int32_t>(0, totalOwned - excludedCount);
            out.hasPlainStack = (totalOwned > extraListTotal);
            return out;
        }

        const std::vector<RE::TESObjectWEAP*>& DawnguardTokenCrossbows()
        {
            static const auto crossbows = [] {
                std::vector<RE::TESObjectWEAP*> eligible;
                if (auto* data = RE::TESDataHandler::GetSingleton()) {
                    for (auto* weapon : data->GetFormArray<RE::TESObjectWEAP>()) {
                        if (!weapon || weapon->IsDeleted()) {
                            continue;
                        }
                        const auto* origin = weapon->GetFile(0);
                        const auto* name = weapon->GetName();
                        if (origin && Core::IsGen1TokenCrossbow(origin->GetFilename(),
                                Core::ToSkyrimWeaponKind(static_cast<int>(weapon->GetWeaponType())),
                                weapon->GetPlayable(), weapon->formEnchanting != nullptr,
                                weapon->GetGoldValue(), name ? name : "")) {
                            eligible.push_back(weapon);
                        }
                    }
                }
                std::ranges::sort(eligible, {}, [](const auto* weapon) {
                    return std::pair{ weapon->GetAttackDamage(), weapon->GetFormID() };
                });
                if (eligible.empty()) {
                    SKSE::log::warn("CraftingRuntime: no playable unenchanted Dawnguard.esm crossbows for generation-one tokens.");
                }
                return eligible;
            }();
            return crossbows;
        }

        // 검수 M1, m3: 엔진 폼 조회는 g_rngMutex 밖에서 수행하고, IncludeModdedBasesInTokenPool=true 시
        // TESDataHandler의 플레이 가능·비퀘스트 모드 장비도 티어별 풀에 1회 캐싱해 포함한다.
        [[nodiscard]] std::vector<RE::TESBoundObject*> CollectBaseCandidatesForToken(
            std::uint8_t tier,
            Core::TokenSlotGroup slotGroup,
            bool includeDawnguardCrossbows = false)
        {
            std::vector<RE::TESBoundObject*> valid;
            if (slotGroup == Core::TokenSlotGroup::Belt) {
                // T1: Leather/Heavy, T2: +Chain, T3: +Rustic, T4..T5: +Stygian Vise
                const std::size_t maxBelts = (tier >= 4) ? 5 : (tier == 3 ? 4 : (tier == 2 ? 3 : 2));
                for (std::size_t i = 0; i < std::min<std::size_t>(maxBelts, FormIds::kBeltBaseForms.size()); ++i) {
                    if (auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::kBeltBaseForms[i])) {
                        valid.push_back(misc);
                    }
                }
                return valid;
            }

            const std::size_t tIdx = std::clamp<std::size_t>(tier >= 1 ? tier - 1 : 0, 0, 4);
            const auto& vanillaIds = GetVanillaPool(slotGroup).byTier[tIdx];
            for (const auto fid : vanillaIds) {
                if (auto* obj = RE::TESForm::LookupByID<RE::TESBoundObject>(fid)) {
                    valid.push_back(obj);
                }
            }
            const auto* crossbows = includeDawnguardCrossbows && slotGroup == Core::TokenSlotGroup::TwoHandOrRangedWeapon
                ? &DawnguardTokenCrossbows() : nullptr;
            if (crossbows) {
                if (const auto index = Core::Gen1TokenCrossbowIndex(tier, crossbows->size())) {
                    valid.push_back((*crossbows)[*index]);
                }
            }

            if (g_config && g_config->includeModdedBasesInTokenPool) {
                static std::array<std::vector<RE::TESBoundObject*>, Core::kTokenSlotGroupCount> s_moddedBySlot;
                static bool s_moddedBuilt = false;
                if (!s_moddedBuilt) {
                    s_moddedBuilt = true;
                    if (auto* handler = RE::TESDataHandler::GetSingleton()) {
                        for (auto* weap : handler->GetFormArray<RE::TESObjectWEAP>()) {
                            if (!weap || !weap->GetPlayable() || weap->GetGoldValue() <= 0) continue;
                            const char* nm = weap->GetName();
                            if (!nm || nm[0] == '\0') continue;
                            const auto sg = EquipmentSync::IsTwoHandedWeapon(weap)
                                ? Core::TokenSlotGroup::TwoHandOrRangedWeapon
                                : Core::TokenSlotGroup::OneHandWeapon;
                            auto& vec = s_moddedBySlot[static_cast<std::size_t>(sg)];
                            if (vec.size() < 256) vec.push_back(weap);
                        }
                        for (auto* armor : handler->GetFormArray<RE::TESObjectARMO>()) {
                            if (!IsArmorPlayable(armor) || armor->GetGoldValue() <= 0) continue;
                            const char* nm = armor->GetName();
                            if (!nm || nm[0] == '\0') continue;
                            const auto eqOpt = EquipmentSync::ClassifyArmorEquipSlot(armor);
                            if (!eqOpt.has_value()) continue;
                            const auto sg = EquipmentSync::EquipSlotToTokenGroup(*eqOpt, false);
                            auto& vec = s_moddedBySlot[static_cast<std::size_t>(sg)];
                            if (vec.size() < 256) vec.push_back(armor);
                        }
                    }
                }
                const auto& extra = s_moddedBySlot[static_cast<std::size_t>(slotGroup)];
                for (auto* form : extra) {
                    // The tier-ranked Dawnguard pool already supplied its one candidate.
                    if (!crossbows ||
                        std::ranges::find(*crossbows, form->As<RE::TESObjectWEAP>()) == crossbows->end()) {
                        valid.push_back(form);
                    }
                }
            }
            return valid;
        }

        struct Gen1TokenCandidate
        {
            RE::TESBoundObject* form;
            Core::Gen1EquipmentCategory category;
        };

        struct Gen1TokenIdentification
        {
            RE::TESObjectMISC* tokenForm;
            RE::TESObjectMISC* wisdomForm;
            std::uint32_t itemLevel;
            Core::Gen1Rarity rarity;
            std::vector<Gen1TokenCandidate> candidates;
        };

        using Gen1TokenCheck = std::variant<Gen1TokenIdentification, std::string_view>;

        [[nodiscard]] Gen1TokenCheck PrepareGen1Identification(RE::PlayerCharacter* player,
            std::uint8_t tier, Core::ItemRarity rarity, Core::TokenSlotGroup slotGroup, bool uniqueToken = false)
        {
            const auto features = Core::ActiveContentFeatures();
            if (!features.identification) {
                return std::string_view("봉인 토큰 감정은 아직 열리지 않았습니다.");
            }
            if (uniqueToken) {
                return std::string_view("고유 토큰 감정은 아직 열리지 않았습니다.");
            }
            const bool belt = slotGroup == Core::TokenSlotGroup::Belt;
            if (belt && !(features.virtualSlots && features.charms)) {
                return std::string_view("허리띠 토큰 감정은 아직 열리지 않았습니다.");
            }
            if (!player || !g_gen1ItemPack) {
                return std::string_view("아이템 데이터가 아직 준비되지 않았습니다.");
            }
            const auto& levels = g_gen1ItemPack->Rules().tokenTierItemLevel;
            if (tier == 0 || tier > levels.size() ||
                (rarity != Core::ItemRarity::Magic && rarity != Core::ItemRarity::Rare) ||
                static_cast<std::size_t>(slotGroup) >= Core::kDroppableTokenSlotGroupCount) {
                return std::string_view("잘못된 봉인 토큰 정보입니다.");
            }

            auto* token = FormIds::Lookup<RE::TESObjectMISC>(FormIds::SealedTokenLocalFormId(tier, rarity, slotGroup));
            auto* wisdom = LookupGen1WisdomForm();
            if (!token || !wisdom) {
                return std::string_view("봉인 토큰 또는 감정 주문서를 게임 데이터에서 찾지 못했습니다.");
            }
            if (CountBoundObjectInInventory(player, token) < 1) {
                return std::string_view("감정에 사용할 수 있는 봉인 토큰이 없습니다.");
            }
            if (CountBoundObjectInInventory(player, wisdom) < 1) {
                return std::string_view("감정 주문서가 부족합니다.");
            }
            if (!ItemTracker::HasGen1TrackingSpace()) {
                return std::string_view("추적할 수 있는 장비 수가 한도에 도달했습니다.");
            }

            Gen1TokenIdentification plan{
                token, wisdom, levels[tier - 1],
                rarity == Core::ItemRarity::Magic ? Core::Gen1Rarity::Magic : Core::Gen1Rarity::Rare,
                {}
            };
            if (belt) {
                if (!Core::CanIdentifyGen1Item(*g_gen1ItemPack, Core::Gen1ItemFamily::Belt,
                        std::nullopt, plan.itemLevel, plan.rarity)) {
                    return std::string_view("감정할 허리띠 베이스 또는 어픽스 후보가 없습니다.");
                }
                return plan;
            }
            std::unordered_set<RE::FormID> seen;
            std::map<std::pair<Core::Gen1ItemFamily, std::optional<Core::Gen1Defence>>, bool> available;
            for (auto* form : CollectBaseCandidatesForToken(tier, slotGroup, true)) {
                if (!form || form->IsDeleted()) {
                    continue;
                }
                const auto category = EquipmentSync::ClassifyGen1Equipment(form);
                if (!category || Core::Gen1TokenGroupForFamily(category->family) != slotGroup ||
                    !seen.insert(form->GetFormID()).second) {
                    continue;
                }
                // The optional modded pool can also contain enchanted crossbows.
                if (const auto* weapon = form->As<RE::TESObjectWEAP>();
                    category->family == Core::Gen1ItemFamily::Crossbow && weapon && weapon->formEnchanting) {
                    continue;
                }
                if (!ItemTracker::CanTrackGen1BaseForm(form->GetFormID())) {
                    continue;
                }
                const auto [position, first] = available.try_emplace({ category->family, category->defence }, false);
                if (first) {
                    position->second = Core::CanIdentifyGen1Item(
                        *g_gen1ItemPack, category->family, category->defence, plan.itemLevel, plan.rarity);
                }
                if (position->second) {
                    plan.candidates.push_back({ form, *category });
                }
            }
            if (plan.candidates.empty()) {
                return std::string_view("감정할 베이스 장비 또는 어픽스 후보가 없습니다.");
            }
            return plan;
        }

        std::int64_t ChangeGen1IdentificationCost(
            RE::PlayerCharacter* player, RE::TESObjectMISC* form, std::int32_t amount)
        {
            const auto before = player->GetItemCount(form);
            if (amount > 0) {
                player->AddObjectToContainer(form, nullptr, amount, nullptr);
            } else {
                player->RemoveItem(form, -amount, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            }
            const auto delta = static_cast<std::int64_t>(player->GetItemCount(form)) - before;
            if (delta != 0 && delta != amount) {
                SKSE::log::error("CraftingRuntime: unexpected identification cost delta {} for {:08X} (expected {}).",
                    delta, form->GetFormID(), amount);
            }
            return delta;
        }

        bool RestoreGen1IdentificationDebit(
            RE::PlayerCharacter* player, RE::TESObjectMISC* form, std::int64_t debited)
        {
            if (debited <= 0) {
                return true;
            }
            return std::in_range<std::int32_t>(debited) &&
                ChangeGen1IdentificationCost(player, form, static_cast<std::int32_t>(debited)) == debited;
        }

        // 번호 없는 묶음이 아직 플레이어에게 있는지 본다. targetExtra가 없으면 일반 스택을 찾는다.
        bool HoldsUnnumberedTarget(RE::PlayerCharacter* player, RE::TESBoundObject* baseObj, const RE::ExtraDataList* targetExtra)
        {
            if (!targetExtra) return InspectUntrackedItems(player, baseObj).hasPlainStack;
            if (auto* changes = player->GetInventoryChanges(true); changes && changes->entryList) {
                for (auto* entry : *changes->entryList) {
                    if (!entry || entry->object != baseObj || !entry->extraLists) continue;
                    for (auto* extra : *entry->extraLists) {
                        if (extra != targetExtra) continue;
                        const auto* unique = extra->GetByType<RE::ExtraUniqueID>();
                        return !unique || unique->uniqueID == 0 || unique->baseID != player->GetFormID();
                    }
                }
            }
            return false;
        }

        // 고른 장비에 화폐 하나를 쓴다. 화폐를 빼는 동안 인벤토리 이벤트를 받은 다른 모드가 그 장비를 옮길 수 있어,
        // 뺀 뒤에 다시 찾는다. 찾지 못하면 같은 종류의 다른 장비로 넘어가지 않고 화폐를 돌려준다.
        template <class Store>
        Core::CurrencySpendResult SpendCurrencyOnEquipment(RE::PlayerCharacter* player, RE::TESObjectMISC* currencyForm,
            RE::TESBoundObject* baseObj, RE::ExtraDataList* targetExtra, const Core::InventoryItemKey& existingKey, Store&& store)
        {
            RE::ExtraDataList* numbered = nullptr;
            return Core::SpendCurrencyOnItem(
                [&] { return -ChangeGen1IdentificationCost(player, currencyForm, -1); },
                [&](std::int64_t debited) { return RestoreGen1IdentificationDebit(player, currencyForm, debited); },
                [&]() -> Core::InventoryItemKey {
                    if (existingKey.IsValid()) {
                        return ItemTracker::FindExtraListByKey(player, baseObj, existingKey) ? existingKey : Core::InventoryItemKey{};
                    }
                    if (!HoldsUnnumberedTarget(player, baseObj, targetExtra)) return {};
                    return ItemTracker::EnsureUniqueId(player, baseObj, targetExtra, &numbered);
                },
                store,
                [&] {
                    if (numbered) numbered->RemoveByType(RE::ExtraDataType::kUniqueID);
                });
        }

        std::string CurrencySpendFailureText(const Core::CurrencySpendResult& spent, std::string_view currencyName)
        {
            if (!spent.refunded) {
                SKSE::log::error("CraftingRuntime: {} could not be refunded ({} taken, stopped at step {}).",
                    currencyName, spent.debited, static_cast<int>(spent.stoppedAt));
            }
            if (spent.stoppedAt == Core::CurrencySpendStep::Debit) {
                return std::format("{} 차감에 실패했{}", currencyName,
                    spent.refunded ? "습니다." : "고 차감된 화폐를 모두 돌려주지 못했습니다.");
            }
            return std::format("{}에 실패{}", spent.stoppedAt == Core::CurrencySpendStep::Identity ? "대상 장비 확인" : "장비 기록 저장",
                spent.refunded ? "해 화폐를 되돌렸습니다." : "했고 화폐를 돌려주지 못했습니다.");
        }

        void PublishGen1CharmSlots()
        {
            // Already inside the inventory transaction. PublishState persists once and updates
            // the layer used by empty-slot bonuses, including while the gear panel pauses ticks.
            if (g_treeData && g_treeData->UsesChoiceRules()) (void)Gen1CharmRuntime::PublishState();
            else SaveLoad::PersistCharmSlotsFromSystem();
        }

        RE::TESObjectMISC* LookupGen1CharmMisc(std::string_view charmId)
        {
            const auto localId = Core::Gen1CharmLocalFormId(charmId);
            auto* form = localId ? FormIds::Lookup<RE::TESObjectMISC>(*localId) : nullptr;
            if (!form || form->IsDeleted()) {
                return nullptr;
            }
            const auto contentId = Core::Gen1CharmIdFromLocalFormId(FormIds::ResolveLocalFormIdIfOurs(form->GetFormID()));
            return contentId == charmId ? form : nullptr;
        }

        bool ChangeGen1CharmCount(RE::PlayerCharacter* player, RE::TESObjectMISC* form, std::int32_t amount)
        {
            const auto delta = ChangeGen1IdentificationCost(player, form, amount);
            if (delta == amount) {
                return true;
            }
            if (delta != 0 && (!std::in_range<std::int32_t>(-delta) ||
                ChangeGen1IdentificationCost(player, form, static_cast<std::int32_t>(-delta)) != -delta)) {
                SKSE::log::error("CraftingRuntime: could not restore charm count for {:08X}.", form->GetFormID());
            }
            return false;
        }

        [[nodiscard]] CraftActionResult IdentifyGen1Token(RE::PlayerCharacter* player,
            std::uint8_t tier, Core::ItemRarity rarity, Core::TokenSlotGroup slotGroup)
        {
            CraftActionResult result;
            SaveLoad::RunSerializedTransaction([&]() {
                const auto check = PrepareGen1Identification(player, tier, rarity, slotGroup);
                if (const auto* reason = std::get_if<std::string_view>(&check)) {
                    result.message = *reason;
                    return;
                }
                const auto& plan = std::get<Gen1TokenIdentification>(check);

                RE::TESBoundObject* form = nullptr;
                std::optional<Core::Gen1ItemRecord> rolled;
                {
                    std::scoped_lock lock(g_rngMutex);
                    if (slotGroup == Core::TokenSlotGroup::Belt) {
                        rolled = Core::IdentifyGen1Item(*g_gen1ItemPack, Core::Gen1ItemFamily::Belt,
                            std::nullopt, plan.itemLevel, plan.rarity, g_rng);
                    } else {
                        const auto& candidate = plan.candidates[std::uniform_int_distribution<std::size_t>(
                            0, plan.candidates.size() - 1)(g_rng)];
                        form = candidate.form;
                        rolled = Core::IdentifyGen1Item(*g_gen1ItemPack, candidate.category.family,
                            candidate.category.defence, plan.itemLevel, plan.rarity, g_rng);
                    }
                }
                if (!rolled || !Core::ValidateGen1ItemRecord(*rolled) ||
                    !Core::ValidateGen1ItemAgainstPack(*g_gen1ItemPack, *rolled)) {
                    result.message = "감정 중 유효한 어픽스를 생성하지 못했습니다.";
                    return;
                }
                if (slotGroup == Core::TokenSlotGroup::Belt) {
                    const auto localId = Core::Gen1BeltLocalFormId(rolled->baseId);
                    form = localId ? FormIds::Lookup<RE::TESObjectMISC>(*localId) : nullptr;
                    if (!form || form->IsDeleted() || !ItemTracker::CanTrackGen1BaseForm(form->GetFormID())) {
                        result.message = "감정한 허리띠 베이스의 게임 폼을 찾지 못했습니다.";
                        return;
                    }
                }
                std::unique_ptr<RE::ExtraDataList, decltype(&UniqueIdUtil::DestroyGameExtraDataList)> extra(
                    UniqueIdUtil::CreateGameExtraDataList(), &UniqueIdUtil::DestroyGameExtraDataList);
                if (!extra) {
                    result.message = "아이템 고유 데이터 할당에 실패했습니다.";
                    return;
                }

                const auto tokenDebited = -ChangeGen1IdentificationCost(player, plan.tokenForm, -1);
                if (tokenDebited != 1) {
                    if (!RestoreGen1IdentificationDebit(player, plan.tokenForm, tokenDebited)) {
                        SKSE::log::error("CraftingRuntime: generation-one token count could not be restored.");
                        result.message = "봉인 토큰 차감에 실패했고 차감된 토큰을 모두 돌려주지 못했습니다.";
                    } else if (tokenDebited > 0) {
                        result.message = "봉인 토큰 차감 수량이 맞지 않아 차감된 토큰을 되돌렸습니다.";
                    } else {
                        result.message = "봉인 토큰 차감에 실패했습니다.";
                    }
                    return;
                }
                const auto wisdomDebited = -ChangeGen1IdentificationCost(player, plan.wisdomForm, -1);
                if (wisdomDebited != 1) {
                    const bool tokenRefunded = RestoreGen1IdentificationDebit(player, plan.tokenForm, tokenDebited);
                    const bool wisdomRefunded = RestoreGen1IdentificationDebit(player, plan.wisdomForm, wisdomDebited);
                    if (tokenRefunded && wisdomRefunded) {
                        result.message = "감정 주문서 차감에 실패해 차감된 감정 비용을 되돌렸습니다.";
                    } else {
                        SKSE::log::error("CraftingRuntime: generation-one identification debit refund incomplete "
                            "(token {}, Wisdom {}).", tokenRefunded, wisdomRefunded);
                        result.message = "감정 주문서 차감에 실패했고 감정 비용을 모두 돌려주지 못했습니다.";
                    }
                    return;
                }

                const auto before = CountBoundObjectInInventory(player, form);
                bool untrackedLeft = false;
                RE::ExtraDataList* addedExtra = nullptr;
                const auto key = ItemTracker::AddObjectWithTrackedUniqueId(player, form, extra.release(), &addedExtra,
                    ItemTracker::UntrackedAddPolicy::RemoveAgain, &untrackedLeft, true);
                if (key.IsValid() && ItemTracker::UpsertGen1(key, form->GetFormID(), *rolled, false, true)) {
                    ItemDisplayNameRuntime::RefreshEquipment(player, key);
                    result.ok = true;
                    result.resultBaseFormId = form->GetFormID();
                    result.resultKey = key;
                    const auto* base = g_gen1ItemPack->FindBase(rolled->baseId);
                    result.message = base->nameKo.value_or(base->nameEn) + " 감정 완료!";
                    return;
                }

                if (key.IsValid()) {
                    if (addedExtra) {
                        player->RemoveItem(form, 1, RE::ITEM_REMOVE_REASON::kRemove, addedExtra, nullptr);
                    }
                    untrackedLeft = CountBoundObjectInInventory(player, form) > before;
                }
                if (untrackedLeft) {
                    // R-15: The engine left the new item in inventory. Refunding it would allow duplicates.
                    result.message = "장비 추적에 실패했습니다. 어픽스 없는 장비가 가방에 들어갔고 감정 비용은 소모되었습니다.";
                    return;
                }
                const bool tokenRefunded = RestoreGen1IdentificationDebit(player, plan.tokenForm, tokenDebited);
                const bool wisdomRefunded = RestoreGen1IdentificationDebit(player, plan.wisdomForm, wisdomDebited);
                if (tokenRefunded && wisdomRefunded) {
                    result.message = "장비 추적에 실패해 토큰과 감정 주문서를 되돌렸습니다.";
                } else {
                    SKSE::log::error("CraftingRuntime: generation-one identification refund incomplete (token {}, Wisdom {}).",
                        tokenRefunded, wisdomRefunded);
                    result.message = "장비 추적에 실패했고 감정 비용을 모두 돌려주지 못했습니다.";
                }
            });
            return result;
        }

        // 검수 C4: 패시브 소켓 주얼을 인벤토리로 원자 반환하는 공용 헬퍼(실패 시 false 반환해 영구 소실 차단)
        [[nodiscard]] bool TryReturnJewelToInventory(
            RE::PlayerCharacter* player,
            const Core::PoEItemRecord& rec,
            Core::InventoryItemKey* outKey = nullptr,
            RE::FormID* outBaseFormId = nullptr)
        {
            if (!player) return false;
            auto* baseObj = RE::TESForm::LookupByID<RE::TESBoundObject>(rec.baseFormId);
            if (!baseObj) {
                baseObj = FormIds::Lookup<RE::TESObjectMISC>(FormIds::JewelLocalFormId(rec.jewelColor));
            }
            if (!baseObj) return false;
            auto* freshExtra = UniqueIdUtil::CreateGameExtraDataList();
            if (!freshExtra) return false;
            bool untrackedLeft = false;
            const auto newKey = ItemTracker::AddObjectWithTrackedUniqueId(
                player, baseObj, freshExtra, nullptr, ItemTracker::UntrackedAddPolicy::RemoveAgain, &untrackedLeft);
            if (!newKey.IsValid()) {
                if (untrackedLeft) {
                    // 재검수 R-15: 주얼 실물은 가방에 들어갔지만 어픽스를 묶지 못했다. 실패로 돌리면 재시도마다 복제되므로
                    // 반환된 것으로 처리하고(소켓에서 뺌) 어픽스 유실을 기록한다.
                    SKSE::log::error("CraftingRuntime: jewel returned without tracking; its affixes could not be attached.");
                    // 노드 회수·전체 회수·교체·직접 회수 어느 경로든 플레이어가 알 수 있게 HUD로 알린다(Codex 지적 7).
                    RE::SendHUDMessage::ShowHUDMessage("주얼을 가방으로 돌려받았지만 추적에 실패해 어픽스가 사라졌습니다.");
                    if (outBaseFormId) *outBaseFormId = baseObj->GetFormID();
                    return true;
                }
                return false;
            }
            ItemTracker::Upsert(newKey, rec, false);
            if (outKey) *outKey = newKey;
            if (outBaseFormId) *outBaseFormId = baseObj->GetFormID();
            return true;
        }
    }

    void CraftingRuntime::Initialize(
        const Core::ItemData* itemData,
        const Core::DataPack* dataPack,
        const Core::PassiveTreeData* treeData,
        const Core::Config* config,
        Core::CharmSystem* charmSystem,
        Core::StatEngine* statEngine,
        const Core::Gen1ItemPack* gen1ItemPack)
    {
        g_itemData = itemData;
        g_dataPack = dataPack;
        g_treeData = treeData;
        g_config = config;
        g_charmSystem = charmSystem;
        g_statEngine = statEngine;
        g_gen1ItemPack = gen1ItemPack;
    }

    std::int32_t CraftingRuntime::CountCurrency(RE::TESObjectREFR* owner, Core::CurrencyKind kind)
    {
        auto* misc = kind == Core::CurrencyKind::ScrollOfWisdom && Core::ActiveContentGeneration() >= 1
            ? LookupGen1WisdomForm()
            : FormIds::Lookup<RE::TESObjectMISC>(FormIds::CurrencyLocalFormId(kind));
        return CountBoundObjectInInventory(owner, misc);
    }

    std::array<std::int32_t, Core::kCurrencyKindCount> CraftingRuntime::CountAllCurrencies(RE::TESObjectREFR* owner)
    {
        std::array<std::int32_t, Core::kCurrencyKindCount> out{};
        if (!owner) {
            return out;
        }
        for (std::size_t i = 0; i < Core::kCurrencyKindCount; ++i) {
            out[i] = CountCurrency(owner, static_cast<Core::CurrencyKind>(i));
        }
        return out;
    }

    std::int32_t CraftingRuntime::CountUniqueTokens(RE::TESObjectREFR* owner)
    {
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::kUniqueSealedToken);
        return CountBoundObjectInInventory(owner, misc);
    }

    std::array<std::int32_t, Core::kCharmKindCount> CraftingRuntime::CountAllCharms(RE::TESObjectREFR* owner)
    {
        std::array<std::int32_t, Core::kCharmKindCount> out{};
        if (!owner) {
            return out;
        }
        for (std::size_t i = 0; i < Core::kCharmKindCount; ++i) {
            auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CharmLocalFormId(static_cast<Core::CharmKind>(i)));
            out[i] = CountBoundObjectInInventory(owner, misc);
        }
        return out;
    }

    bool CraftingRuntime::GrantCurrency(RE::TESObjectREFR* owner, Core::CurrencyKind kind, std::int32_t count)
    {
        if (!owner || count <= 0) {
            return false;
        }
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CurrencyLocalFormId(kind));
        if (!misc) {
            return false;
        }
        const auto before = CountBoundObjectInInventory(owner, misc);
        owner->AddObjectToContainer(misc, nullptr, count, nullptr);
        return CountBoundObjectInInventory(owner, misc) - before == count;
    }

    bool CraftingRuntime::ConsumeCurrency(RE::TESObjectREFR* owner, Core::CurrencyKind kind, std::int32_t count)
    {
        if (!owner || count <= 0) {
            return false;
        }
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CurrencyLocalFormId(kind));
        const auto before = misc ? CountBoundObjectInInventory(owner, misc) : 0;
        if (before < count) {
            return false;
        }
        owner->RemoveItem(misc, count, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
        const auto removed = before - CountBoundObjectInInventory(owner, misc);
        if (removed == count) {
            return true;
        }
        SKSE::log::error("CraftingRuntime: removed {} of {} currency items {:08X}.", removed, count, misc->GetFormID());
        if (removed > 0) {
            owner->AddObjectToContainer(misc, nullptr, removed, nullptr);
        }
        return false;
    }

    bool CraftingRuntime::GrantToken(
        RE::TESObjectREFR* owner,
        std::uint8_t tier,
        Core::ItemRarity rarity,
        Core::TokenSlotGroup slotGroup,
        std::int32_t count)
    {
        if (!owner || count <= 0) {
            return false;
        }
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::SealedTokenLocalFormId(tier, rarity, slotGroup));
        if (!misc) {
            return false;
        }
        owner->AddObjectToContainer(misc, nullptr, count, nullptr);
        return true;
    }

    bool CraftingRuntime::GrantUniqueToken(RE::TESObjectREFR* owner, std::int32_t count)
    {
        if (!owner || count <= 0) return false;
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::kUniqueSealedToken);
        if (!misc) return false;
        owner->AddObjectToContainer(misc, nullptr, count, nullptr);
        return true;
    }

    JewelGrantResult CraftingRuntime::GiveGen1Jewel(RE::PlayerCharacter* owner, const Core::Gen1ItemRecord& item)
    {
        using Delivery = Core::JewelDelivery;
        const auto id = Core::Gen1JewelLocalFormId(item.baseId);
        auto* form = id ? FormIds::Lookup<RE::TESObjectMISC>(*id) : nullptr;
        if (!owner || !form || form->IsDeleted()) return { Delivery::Unchanged, { false, JewelText::unavailable } };
        const auto formId = form->GetFormID();
        const auto before = owner->GetItemCount(form);
        JewelGrantResult failed{ Delivery::Unchanged, { false, JewelText::createFailed } };
        JewelGrantResult plain{ Delivery::Untracked, { false, JewelText::plainOnly, formId } };
        try {
            if (!g_gen1ItemPack ||
                item.itemClass != Core::Gen1ItemClass::Jewel || !Core::ValidateGen1ItemAgainstPack(*g_gen1ItemPack, item) ||
                !ItemTracker::HasGen1TrackingSpace()) {
                return { Delivery::Unchanged, { false, JewelText::unavailable } };
            }
            auto entry = ItemTracker::PrepareNewGen1(formId, item);
            if (!entry) return { Delivery::Unchanged, { false, JewelText::unavailable } };
            JewelGrantResult success{ Delivery::Tracked, { true, JewelText::returned, formId } };
            success.action.resultGen1Record = item;
            RE::ExtraDataList* added = nullptr;
            const auto key = ItemTracker::AddObjectWithTrackedUniqueId(owner, form, UniqueIdUtil::CreateGameExtraDataList(),
                &added, ItemTracker::UntrackedAddPolicy::RemoveAgain, nullptr, true);
            if (key.IsValid()) {
                if (ItemTracker::InsertPreparedGen1(key, std::move(*entry))) {
                    ItemDisplayNameRuntime::RefreshEquipment(owner, key);
                    success.action.resultKey = key;
                    return success;
                }
                if (auto* uid = added->GetByType<RE::ExtraUniqueID>()) uid->uniqueID = 0;
                owner->RemoveItem(form, 1, RE::ITEM_REMOVE_REASON::kRemove, added, nullptr);
            }
        } catch (const std::bad_alloc&) {
            // The inventory delta below also covers failure during engine-side stamp assignment.
        }
        if (Core::FailedJewelDelivery(before, owner->GetItemCount(form)) == Delivery::Untracked) {
            SKSE::log::warn("CraftingRuntime: returned {} without its rolled record; suppressing repeat delivery.", item.baseId);
            RE::SendHUDMessage::ShowHUDMessage(JewelText::plainOnly);
            return plain;
        }
        return failed;
    }

    namespace
    {
        struct JewelIdentificationPlan
        {
            RE::TESObjectMISC* form;
            RE::TESObjectMISC* wisdom;
            std::string_view baseId;
        };

        std::variant<JewelIdentificationPlan, std::string_view> PrepareJewelIdentification(
            RE::PlayerCharacter* player, RE::FormID formId)
        {
            auto* form = RE::TESForm::LookupByID<RE::TESObjectMISC>(formId);
            auto* wisdom = LookupGen1WisdomForm();
            const auto baseId = Core::Gen1JewelBaseIdFromLocalFormId(FormIds::ResolveLocalFormIdIfOurs(formId));
            if (!player || !form || !wisdom || !baseId || !g_gen1ItemPack || !g_config ||
                !Core::ActiveContentFeatures().identification || form->IsDeleted()) return JewelText::unavailable;
            const auto* base = g_gen1ItemPack->FindBase(*baseId);
            if (!base || base->family != Core::Gen1ItemFamily::Jewel || !ItemTracker::HasGen1TrackingSpace())
                return JewelText::unavailable;
            if (player->GetItemCount(wisdom) < 1) return "감정 주문서가 부족합니다.";
            if (UniqueIdUtil::CountRemovablePlainItems(player, form) < 1)
                return "가방에 해당 미감정 주얼이 없습니다.";
            return JewelIdentificationPlan{form, wisdom, *baseId};
        }
    }

    std::string_view GridProvider::IdentifyJewelDisabledReason(RE::PlayerCharacter* player, RE::FormID formId)
    {
        if (SaveLoad::HasPendingGen1Equipment()) return SaveLoad::kGearPending;
        const auto plan = PrepareJewelIdentification(player, formId);
        const auto* reason = std::get_if<std::string_view>(&plan);
        return reason ? *reason : std::string_view{};
    }

    CraftActionResult CraftingRuntime::IdentifyJewel(RE::FormID formId)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        CraftActionResult result;
        if (!SaveLoad::RunSerializedTransaction([&] {
            const auto plan = PrepareJewelIdentification(player, formId);
            if (const auto* reason = std::get_if<std::string_view>(&plan)) {
                result.message = *reason;
                return;
            }
            const auto [form, wisdom, baseId] = std::get<JewelIdentificationPlan>(plan);
            const auto level = SaveLoad::GetStateCopy().exileLevel;
            const auto identify = [&]() -> Core::JewelDelivery {
                const auto before = player->GetItemCount(form);
                try {
                    std::optional<Core::Gen1ItemRecord> item;
                    {
                        std::scoped_lock lock(g_rngMutex);
                        item = Core::IdentifyGen1Jewel(*g_gen1ItemPack, baseId, level, g_config->rareTokenRatio, g_rng);
                    }
                    if (!item) return Core::JewelDelivery::Unchanged;
                    auto grant = GiveGen1Jewel(player, *item);
                    result = std::move(grant.action);
                    return grant.delivery;
                } catch (const std::bad_alloc&) {
                    return Core::FailedJewelDelivery(before, player->GetItemCount(form));
                }
            };
            const auto status = Core::IdentifyJewelWithCosts(player->GetItemCount(wisdom),
                UniqueIdUtil::CountRemovablePlainItems(player, form),
                [&](int count) { return ChangeGen1IdentificationCost(player, wisdom, count); },
                [&](int count) -> std::int64_t {
                    if (count > 0) return ChangeGen1IdentificationCost(player, form, count);
                    const auto before = player->GetItemCount(form);
                    try {
                        UniqueIdUtil::RemovePlainItem(player, form, -count);
                    } catch (const std::bad_alloc&) {
                        // The debit is its observed delta, including a failed inventory allocation.
                    }
                    return player->GetItemCount(form) - before;
                }, identify);
            using Status = Core::JewelIdentification;
            switch (status) {
            case Status::Identified: result.message = "주얼을 감정했습니다."; break;
            case Status::NoWisdom: result.message = "감정 주문서가 부족합니다."; break;
            case Status::NoJewel: result.message = "가방에 해당 미감정 주얼이 없습니다."; break;
            case Status::Failed: result.message = "주얼 감정에 실패해 감정 비용을 되돌렸습니다."; break;
            case Status::RefundIncomplete: result.message = "주얼 감정에 실패했고 비용을 모두 돌려주지 못했습니다."; break;
            }
        }, true)) result.message = SaveLoad::kGearPending;
        return result;
    }

    bool CraftingRuntime::GrantJewel(RE::TESObjectREFR* owner, std::uint8_t jewelColor, std::int32_t count)
    {
        if (!owner || count <= 0) return false;
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::JewelLocalFormId(jewelColor));
        if (!misc) return false;
        owner->AddObjectToContainer(misc, nullptr, count, nullptr);
        return true;
    }

    bool CraftingRuntime::GrantCharm(RE::TESObjectREFR* owner, Core::CharmKind kind, std::int32_t count)
    {
        if (!owner || count <= 0) return false;
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CharmLocalFormId(kind));
        if (!misc) return false;
        owner->AddObjectToContainer(misc, nullptr, count, nullptr);
        return true;
    }

    bool CraftingRuntime::GrantBeltBase(RE::TESObjectREFR* owner, RE::FormID localBeltFormId, std::int32_t count)
    {
        if (!owner || count <= 0 || !FormIds::IsBeltBaseLocalFormId(localBeltFormId)) return false;
        auto* misc = FormIds::Lookup<RE::TESObjectMISC>(localBeltFormId);
        if (!misc) return false;
        owner->AddObjectToContainer(misc, nullptr, count, nullptr);
        return true;
    }

    std::span<const CraftingRuntime::StarterCurrencyGrant> CraftingRuntime::StarterCurrencyGrants() noexcept
    {
        static constexpr std::array<StarterCurrencyGrant, 10> kStarterGrants = {{
            { Core::CurrencyKind::ScrollOfWisdom, 10 },
            { Core::CurrencyKind::Transmutation,   4 },
            { Core::CurrencyKind::Augmentation,    2 },
            { Core::CurrencyKind::Alteration,      4 },
            { Core::CurrencyKind::Regal,           1 },
            { Core::CurrencyKind::Alchemy,         2 },
            { Core::CurrencyKind::Chaos,           2 },
            { Core::CurrencyKind::Scouring,        1 },
            { Core::CurrencyKind::Regret,          2 },
            { Core::CurrencyKind::Jeweller,        2 },
        }};
        return kStarterGrants;
    }

    std::size_t CraftingRuntime::GiveStarterCurrency(RE::PlayerCharacter* player)
    {
        if (!player) {
            return 0;
        }
        const auto kStarterGrants = StarterCurrencyGrants();
        std::size_t grantedKinds = 0;
        for (const auto& g : kStarterGrants) {
            if (GrantCurrency(player, g.kind, g.count)) {
                ++grantedKinds;
            }
        }
        SKSE::log::info("CraftingRuntime: granted starter currency ({}/{} kinds).", grantedKinds, kStarterGrants.size());
        return grantedKinds;
    }

    std::vector<PlayerBagItemEntry> CraftingRuntime::ListPlayerCraftableItems(RE::PlayerCharacter* player)
    {
        std::vector<PlayerBagItemEntry> out;
        if (!player) {
            return out;
        }
        const RE::FormID playerId = player->GetFormID();
        const auto savedState = SaveLoad::GetStateCopy();

        // 검수 m4 + 5~6단계: WEAP/ARMO + SkyrimPoE.esp 벨트/주얼/지도 MISC만 제작 대상으로 열거
        const auto inv = player->GetInventory([](RE::TESBoundObject& obj) {
            if (obj.Is(RE::FormType::Weapon) || obj.Is(RE::FormType::Armor)) {
                return true;
            }
            if (obj.Is(RE::FormType::Misc)) {
                const auto localId = FormIds::ResolveLocalFormIdIfOurs(obj.GetFormID());
                return localId != 0 && (FormIds::IsBeltBaseLocalFormId(localId) ||
                    (g_gen1ItemPack && Core::Gen1BeltBaseIdFromLocalFormId(localId).has_value()) ||
                    (g_gen1ItemPack && Core::Gen1JewelBaseIdFromLocalFormId(localId)) ||
                    FormIds::JewelColorFromLocalFormId(localId).has_value() ||
                    FormIds::IsMapItemLocalFormId(localId));
            }
            return false;
        });

        for (const auto& [obj, pair] : inv) {
            const std::int32_t totalCount = pair.first;
            const auto& entryData = pair.second;
            if (!obj || totalCount <= 0) {
                continue;
            }
            auto* weap = obj->As<RE::TESObjectWEAP>();
            auto* armor = obj->As<RE::TESObjectARMO>();
            auto* misc = obj->As<RE::TESObjectMISC>();
            if (!weap && !armor && !misc) {
                continue;
            }

            Core::EquipSlot eqSlot = Core::EquipSlot::MainHand;
            Core::TokenSlotGroup slotGroup = Core::TokenSlotGroup::OneHandWeapon;
            Core::DefenseSubtype defSub = Core::DefenseSubtype::None;
            bool isAmulet = false;
            std::uint8_t jewelColor = 0;
            std::string wTag;

            if (weap) {
                if (!weap->GetPlayable()) continue;
                const bool twoH = EquipmentSync::IsTwoHandedWeapon(weap);
                eqSlot = Core::EquipSlot::MainHand;
                slotGroup = twoH ? Core::TokenSlotGroup::TwoHandOrRangedWeapon : Core::TokenSlotGroup::OneHandWeapon;
                wTag = EquipmentSync::ClassifyWeaponTag(weap);
            } else if (armor) {
                if (!IsArmorPlayable(armor)) continue;
                const auto slotOpt = EquipmentSync::ClassifyArmorEquipSlot(armor);
                if (!slotOpt.has_value()) {
                    continue;  // 결정 156: 외형 전용 바디슬롯은 제작 대상 제외
                }
                eqSlot = *slotOpt;
                slotGroup = EquipmentSync::EquipSlotToTokenGroup(eqSlot, false);
                defSub = EquipmentSync::ClassifyDefenseSubtype(armor);
                isAmulet = (eqSlot == Core::EquipSlot::Amulet);
            } else {
                const auto localId = FormIds::ResolveLocalFormIdIfOurs(misc->GetFormID());
                if (FormIds::IsBeltBaseLocalFormId(localId) ||
                    (g_gen1ItemPack && Core::Gen1BeltBaseIdFromLocalFormId(localId).has_value())) {
                    eqSlot = Core::EquipSlot::Belt;
                    slotGroup = Core::TokenSlotGroup::Belt;
                } else if (g_gen1ItemPack && Core::Gen1JewelBaseIdFromLocalFormId(localId)) {
                    eqSlot = Core::EquipSlot::Belt;
                    slotGroup = Core::TokenSlotGroup::Jewel;
                } else if (const auto jColor = FormIds::JewelColorFromLocalFormId(localId); jColor.has_value()) {
                    eqSlot = Core::EquipSlot::Belt;  // 주얼은 장비 슬롯 비귀속(slotGroup=Jewel로 판별)
                    slotGroup = Core::TokenSlotGroup::Jewel;
                    jewelColor = *jColor;
                } else if (FormIds::IsMapItemLocalFormId(localId)) {
                    eqSlot = Core::EquipSlot::Belt;  // 지도는 장비 슬롯 비귀속(slotGroup=Map으로 판별)
                    slotGroup = Core::TokenSlotGroup::Map;
                } else {
                    continue;
                }
            }

            const std::string name = obj->GetName() ? obj->GetName() : "";
            std::int32_t accountedCount = 0;
            const auto firstOfForm = static_cast<std::ptrdiff_t>(out.size());

            if (entryData && entryData->extraLists) {
                for (auto* extra : *entryData->extraLists) {
                    if (!extra) continue;
                    const std::int32_t cnt = std::max<std::int32_t>(1, extra->GetCount());
                    accountedCount += cnt;
                    const bool worn = extra->HasType<RE::ExtraWorn>() || extra->HasType<RE::ExtraWornLeft>();
                    std::uint16_t uid = 0;
                    std::optional<Core::PoEItemRecord> poeRec;
                    if (const auto* unique = extra->GetByType<RE::ExtraUniqueID>()) {
                        if (unique->baseID == playerId && unique->uniqueID != 0) {
                            uid = unique->uniqueID;
                            poeRec = ItemTracker::FindByKey(Core::InventoryItemKey{ playerId, uid });
                        }
                    }

                    const Core::InventoryItemKey thisKey{ playerId, uid };
                    const bool isVirtualRing2 = (uid != 0) &&
                        savedState.virtualRing2BaseFormId == obj->GetFormID() &&
                        savedState.virtualRing2Key == thisKey;
                    const bool isVirtualBelt = (uid != 0) &&
                        savedState.virtualBeltBaseFormId == obj->GetFormID() &&
                        savedState.virtualBeltKey == thisKey;

                    PlayerBagItemEntry item;
                    item.baseFormId = obj->GetFormID();
                    item.uniqueId = uid;
                    item.count = cnt;
                    item.temperHealth = EquipmentSync::TemperHealth(extra);
                    item.isVirtualEquipped = (isVirtualRing2 || isVirtualBelt);
                    item.equipped = worn || item.isVirtualEquipped;
                    item.displayName = name;
                    item.equipSlot = isVirtualRing2 ? Core::EquipSlot::Ring2 : eqSlot;
                    item.slotGroup = slotGroup;
                    item.defenseSubtype = defSub;
                    item.isAmulet = isAmulet;
                    item.jewelColor = jewelColor;
                    item.weaponTag = wTag;
                    if (poeRec) {
                        item.hasPoERecord = true;
                        item.record = *poeRec;
                    }
                    out.push_back(std::move(item));
                }
            }

            const std::int32_t plainRem = totalCount - accountedCount;
            // 번호 없는 가방 개체는 장비 탭에서 한 줄이 된다. 그 줄에 화폐를 쓸 때 고를 개체의 담금질을 보인다.
            auto ofForm = std::ranges::subrange(out.begin() + firstOfForm, out.end());
            const auto unnumbered = [](const PlayerBagItemEntry& entry) { return entry.uniqueId == 0 && !entry.equipped; };
            if (std::ranges::any_of(ofForm, [&](const auto& entry) { return unnumbered(entry) && entry.temperHealth != 1.0; })) {
                const auto target = InspectUntrackedItems(player, obj, true);
                if (target.hasPlainStack || target.bagUntracked) {
                    const double temperHealth = target.hasPlainStack ? 1.0 : EquipmentSync::TemperHealth(target.bagUntracked);
                    for (auto& entry : ofForm) {
                        if (unnumbered(entry)) entry.temperHealth = temperHealth;
                    }
                }
            }
            if (plainRem > 0) {
                const bool plainBeltEquipped = (slotGroup == Core::TokenSlotGroup::Belt) &&
                    savedState.virtualBeltBaseFormId == obj->GetFormID() &&
                    !savedState.virtualBeltKey.IsValid();

                PlayerBagItemEntry plain;
                plain.baseFormId = obj->GetFormID();
                plain.uniqueId = 0;
                plain.count = plainRem;
                plain.isVirtualEquipped = plainBeltEquipped;
                plain.equipped = plainBeltEquipped;
                plain.displayName = name;
                plain.equipSlot = eqSlot;
                plain.slotGroup = slotGroup;
                plain.defenseSubtype = defSub;
                plain.isAmulet = isAmulet;
                plain.jewelColor = jewelColor;
                plain.weaponTag = wTag;
                out.push_back(std::move(plain));
            }
        }

        // 정렬: 장착 중 먼저 → 희귀도 높은 순 → 이름 순
        std::sort(out.begin(), out.end(), [](const PlayerBagItemEntry& a, const PlayerBagItemEntry& b) {
            if (a.equipped != b.equipped) return a.equipped > b.equipped;
            const auto ra = a.hasPoERecord ? static_cast<int>(a.record.rarity) : -1;
            const auto rb = b.hasPoERecord ? static_cast<int>(b.record.rarity) : -1;
            if (ra != rb) return ra > rb;
            return a.displayName < b.displayName;
        });
        return out;
    }

    std::vector<PlayerTokenStackEntry> CraftingRuntime::ListPlayerTokens(RE::PlayerCharacter* player)
    {
        std::vector<PlayerTokenStackEntry> out;
        if (!player) {
            return out;
        }
        auto scanRange = [&](RE::FormID startId, std::size_t count) {
            for (std::size_t offset = 0; offset < count; ++offset) {
                const RE::FormID localId = startId + static_cast<RE::FormID>(offset);
                auto* misc = FormIds::Lookup<RE::TESObjectMISC>(localId);
                if (!misc) continue;
                const std::int32_t cnt = CountBoundObjectInInventory(player, misc);
                if (cnt <= 0) continue;
                const auto decoded = FormIds::DecodeSealedTokenLocalFormId(localId);
                if (!decoded) continue;

                PlayerTokenStackEntry st;
                st.localFormId = localId;
                st.tier = decoded->tier;
                st.rarity = decoded->rarity;
                st.slotGroup = decoded->slotGroup;
                st.count = cnt;
                st.displayName = misc->GetName() ? misc->GetName() : "";
                out.push_back(std::move(st));
            }
        };
        scanRange(FormIds::kSealedTokenBase, FormIds::kSealedTokenCount);
        scanRange(FormIds::kBeltTokenBase, FormIds::kBeltTokenCount);

        if (auto* uniqMisc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::kUniqueSealedToken)) {
            const std::int32_t uCnt = CountBoundObjectInInventory(player, uniqMisc);
            if (uCnt > 0) {
                PlayerTokenStackEntry u;
                u.localFormId = FormIds::kUniqueSealedToken;
                u.tier = 5;
                u.rarity = Core::ItemRarity::Unique;
                u.slotGroup = Core::TokenSlotGroup::Body;
                u.isUniqueToken = true;
                u.count = uCnt;
                u.displayName = uniqMisc->GetName() ? uniqMisc->GetName() : "고유 봉인 토큰";
                out.push_back(std::move(u));
            }
        }

        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            if (a.isUniqueToken != b.isUniqueToken) return a.isUniqueToken > b.isUniqueToken;
            if (a.tier != b.tier) return a.tier > b.tier;
            if (a.rarity != b.rarity) return a.rarity > b.rarity;
            return a.slotGroup < b.slotGroup;
        });
        return out;
    }

    std::string_view CraftingRuntime::IdentifyTokenDisabledReason(
        RE::PlayerCharacter* player, const PlayerTokenStackEntry& token)
    {
        if (Core::ActiveContentGeneration() == 0) {
            return {};
        }
        const auto check = PrepareGen1Identification(player, token.tier, token.rarity, token.slotGroup, token.isUniqueToken);
        if (const auto* reason = std::get_if<std::string_view>(&check)) {
            return *reason;
        }
        return {};
    }

    CraftActionResult CraftingRuntime::IdentifyToken(
        std::uint8_t tier,
        Core::ItemRarity rarity,
        Core::TokenSlotGroup slotGroup)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (Core::ActiveContentGeneration() >= 1) {
            return IdentifyGen1Token(player, tier, rarity, slotGroup);
        }
        CraftActionResult res;
        if (!player || !g_itemData || !g_itemData->IsLoaded()) {
            res.message = "아이템 데이터가 아직 준비되지 않았습니다.";
            return res;
        }

        const RE::FormID tokenLocalId = FormIds::SealedTokenLocalFormId(tier, rarity, slotGroup);
        auto* tokenMisc = FormIds::Lookup<RE::TESObjectMISC>(tokenLocalId);
        auto* wisdomMisc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CurrencyLocalFormId(Core::CurrencyKind::ScrollOfWisdom));
        if (!tokenMisc || !wisdomMisc) {
            res.message = "토큰 또는 감정 주문서 폼을 찾을 수 없습니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            if (CountBoundObjectInInventory(player, tokenMisc) < 1) {
                res.message = "해당 봉인 토큰을 보유하고 있지 않습니다.";
                return;
            }
            if (CountBoundObjectInInventory(player, wisdomMisc) < 1) {
                res.message = "감정 주문서가 부족합니다.";
                return;
            }

            // 검수 M1, m3: 엔진 폼 조회는 g_rngMutex 밖에서 수행
            const auto candidates = CollectBaseCandidatesForToken(tier, slotGroup);
            if (candidates.empty()) {
                res.message = "감정에 사용할 베이스 장비를 찾지 못했습니다.";
                return;
            }
            RE::TESBoundObject* baseObj = nullptr;
            {
                std::scoped_lock lock(g_rngMutex);
                std::uniform_int_distribution<std::size_t> dist(0, candidates.size() - 1);
                baseObj = candidates[dist(g_rng)];
            }

            Core::DefenseSubtype defSub = Core::DefenseSubtype::None;
            std::string wTag;
            bool isAmulet = false;
            std::string implicitId;
            if (auto* weap = baseObj->As<RE::TESObjectWEAP>()) {
                wTag = EquipmentSync::ClassifyWeaponTag(weap);
            } else if (auto* armor = baseObj->As<RE::TESObjectARMO>()) {
                defSub = EquipmentSync::ClassifyDefenseSubtype(armor);
                const auto slotOpt = EquipmentSync::ClassifyArmorEquipSlot(armor);
                isAmulet = (slotOpt == Core::EquipSlot::Amulet);
            } else if (auto* misc = baseObj->As<RE::TESObjectMISC>(); misc && slotGroup == Core::TokenSlotGroup::Belt) {
                const auto localId = FormIds::ResolveLocalFormIdIfOurs(misc->GetFormID());
                if (const auto* beltDef = g_itemData->FindBeltByLocalFormId(localId)) {
                    implicitId = beltDef->implicitAffixId;
                }
            }

            const auto st = SaveLoad::GetStateCopy();
            Core::PoEItemRecord rolled;
            {
                std::scoped_lock lock(g_rngMutex);
                rolled = Core::ItemCrafting::IdentifyToken(
                    tier, rarity, slotGroup, defSub, wTag, isAmulet,
                    baseObj->GetFormID(), st.exileLevel, *g_itemData, g_rng, implicitId);
            }
            if (rolled.affixes.empty()) {
                res.message = "감정 중 유효한 어픽스를 생성하지 못했습니다.";
                return;
            }

            // 검수 M5: 롤링 성공 확정 후에만 게임 ExtraDataList 할당
            auto* freshExtra = UniqueIdUtil::CreateGameExtraDataList();
            if (!freshExtra) {
                res.message = "아이템 고유 데이터 할당에 실패했습니다.";
                return;
            }

            // 원자 반영: 토큰 1 + 감정 주문서 1 차감 → AddObjectWithTrackedUniqueId로 엔진 최종 UID 확정 → ItemTracker 등록
            player->RemoveItem(tokenMisc, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            player->RemoveItem(wisdomMisc, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            bool untrackedLeft = false;
            const Core::InventoryItemKey key = ItemTracker::AddObjectWithTrackedUniqueId(
                player, baseObj, freshExtra, nullptr, ItemTracker::UntrackedAddPolicy::RemoveAgain, &untrackedLeft);
            if (!key.IsValid()) {
                if (untrackedLeft) {
                    // 재검수 R-15: 장비가 추적 없이 이미 들어갔고 되돌리지도 못했다. 환불하면 장비가 복제되므로 소모로 처리한다.
                    res.message = "감정 장비의 고유 ID 추적에 실패했습니다. 장비는 어픽스 없이 가방에 들어갔고 토큰은 소모되었습니다.";
                    return;
                }
                // C-5: 추적 ID 확정 실패 시 차감한 토큰·감정 주문서를 환불한다(장비는 들어가지 않았거나 되돌려짐).
                player->AddObjectToContainer(tokenMisc, nullptr, 1, nullptr);
                player->AddObjectToContainer(wisdomMisc, nullptr, 1, nullptr);
                res.message = "감정 장비의 고유 ID 추적에 실패해 토큰과 감정 주문서를 되돌렸습니다.";
                return;
            }
            ItemTracker::Upsert(key, rolled, false);

            res.ok = true;
            res.resultBaseFormId = baseObj->GetFormID();
            res.resultKey = key;
            res.resultRecord = rolled;
            res.message = std::string(baseObj->GetName() ? baseObj->GetName() : "장비") + " 감정 완료!";
        });

        return res;
    }

    CraftActionResult CraftingRuntime::IdentifyUniqueToken(std::string_view forcedUniqueId)
    {
        CraftActionResult res;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (Core::ActiveContentGeneration() >= 1) {
            PlayerTokenStackEntry token;
            token.isUniqueToken = true;
            res.message = IdentifyTokenDisabledReason(player, token);
            return res;
        }
        if (!player || !g_itemData || !g_itemData->IsLoaded() || g_itemData->AllUniques().empty()) {
            res.message = "고유 아이템 데이터가 준비되지 않았습니다.";
            return res;
        }
        auto* tokenMisc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::kUniqueSealedToken);
        auto* wisdomMisc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CurrencyLocalFormId(Core::CurrencyKind::ScrollOfWisdom));
        if (!tokenMisc || !wisdomMisc) {
            res.message = "고유 토큰 또는 감정 주문서 폼을 찾을 수 없습니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            if (CountBoundObjectInInventory(player, tokenMisc) < 1) {
                res.message = "고유 봉인 토큰이 없습니다.";
                return;
            }
            if (CountBoundObjectInInventory(player, wisdomMisc) < 1) {
                res.message = "감정 주문서가 부족합니다.";
                return;
            }

            const Core::UniqueDefinition* chosen = nullptr;
            if (!forcedUniqueId.empty()) {
                chosen = g_itemData->FindUnique(forcedUniqueId);
            } else {
                const auto& all = g_itemData->AllUniques();
                std::scoped_lock lock(g_rngMutex);
                std::uniform_int_distribution<std::size_t> dist(0, all.size() - 1);
                chosen = &all[dist(g_rng)];
            }
            if (!chosen) {
                res.message = "유효한 고유 아이템 정의를 찾지 못했습니다.";
                return;
            }

            RE::TESBoundObject* baseObj = nullptr;
            if (chosen->slotGroup == Core::TokenSlotGroup::Belt && FormIds::IsBeltBaseLocalFormId(chosen->baseFormId)) {
                baseObj = FormIds::Lookup<RE::TESBoundObject>(chosen->baseFormId);
            } else {
                baseObj = RE::TESForm::LookupByID<RE::TESBoundObject>(chosen->baseFormId);
            }
            if (!baseObj) {
                res.message = "고유 아이템 베이스 폼(0x" + std::to_string(chosen->baseFormId) + ")을 찾지 못했습니다.";
                return;
            }

            const auto st = SaveLoad::GetStateCopy();
            const std::uint32_t iLvl = std::max(chosen->reqLevel, std::clamp<std::uint32_t>(st.exileLevel, 1, Core::kMaxExileLevel));
            Core::PoEItemRecord rolled;
            {
                std::scoped_lock lock(g_rngMutex);
                rolled = Core::ItemCrafting::RollUniqueItem(*chosen, baseObj->GetFormID(), iLvl, *g_itemData, g_rng);
            }

            auto* freshExtra = UniqueIdUtil::CreateGameExtraDataList();
            if (!freshExtra) {
                res.message = "고유 아이템 데이터 할당에 실패했습니다.";
                return;
            }

            player->RemoveItem(tokenMisc, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            player->RemoveItem(wisdomMisc, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            bool untrackedLeft = false;
            const Core::InventoryItemKey key = ItemTracker::AddObjectWithTrackedUniqueId(
                player, baseObj, freshExtra, nullptr, ItemTracker::UntrackedAddPolicy::RemoveAgain, &untrackedLeft);
            if (!key.IsValid()) {
                if (untrackedLeft) {
                    // 재검수 R-15: 베이스 아이템이 추적 없이 이미 들어갔다. 환불하면 복제되므로 소모로 처리한다.
                    res.message = "고유 아이템 추적 ID 등록에 실패했습니다. 베이스 아이템만 가방에 들어갔고 토큰은 소모되었습니다.";
                    return;
                }
                // C-5: 추적 ID 확정 실패 시 차감한 고유 토큰·감정 주문서를 환불한다.
                player->AddObjectToContainer(tokenMisc, nullptr, 1, nullptr);
                player->AddObjectToContainer(wisdomMisc, nullptr, 1, nullptr);
                res.message = "고유 아이템 추적 ID 등록에 실패해 토큰과 감정 주문서를 되돌렸습니다.";
                return;
            }
            ItemTracker::Upsert(key, rolled, false);

            res.ok = true;
            res.resultBaseFormId = baseObj->GetFormID();
            res.resultKey = key;
            res.resultRecord = rolled;
            res.message = "[고유] " + chosen->koName + " 감정 완료!";
        });

        return res;
    }

    namespace
    {
        struct Gen1CurrencyTarget
        {
            RE::ExtraDataList* extra;
            Core::InventoryItemKey key;
            Core::Gen1ItemRecord record;
            Core::Gen1CurrencyOptions options;
            bool newRecord;
        };

        std::optional<Gen1CurrencyTarget> PrepareGen1CurrencyTarget(RE::PlayerCharacter* player,
            RE::TESBoundObject* baseObj, Core::Gen1EquipmentCategory category, std::uint16_t uniqueId,
            Core::UntrackedCraftingPool pool, bool dryRun, std::string& reason, std::optional<Core::EquipSlot> equippedSlot = std::nullopt)
        {
            const auto baseFormId = baseObj->GetFormID();
            const bool jewel = category.family == Core::Gen1ItemFamily::Jewel;
            // 추적 장비는 키로 고르고 미추적 장비는 요청에 착용 칸이 있으면 착용 후보로 한정한다.
            RE::ExtraDataList* targetExtra = nullptr;
            Core::InventoryItemKey existingKey{};
            if (uniqueId != 0) {
                existingKey = Core::InventoryItemKey{ player->GetFormID(), uniqueId };
                targetExtra = ItemTracker::FindExtraListByKey(player, baseObj, existingKey);
                if (!targetExtra) {
                    reason = jewel ? kMissingBagJewel : "가방에서 대상 장비를 찾지 못했습니다.";
                    return std::nullopt;
                }
            } else {
                // 장비 탭은 다른 주인의 번호를 단 미추적 개체도 UID 0으로 보여 준다. 그 탭의 요청은 같은 규칙으로 찾는다.
                const auto untracked = InspectUntrackedItems(player, baseObj, pool != Core::UntrackedCraftingPool::Unnumbered);
                const auto target = Core::SelectUntrackedCraftingTarget({
                    .any = untracked.untrackedTotal > 0,
                    .plainStack = untracked.hasPlainStack,
                    .bagExtra = untracked.bagUntracked != nullptr,
                    .worn = untracked.wornUntracked != nullptr,
                    .mainHand = untracked.mainHandUntracked != nullptr,
                    .offHand = untracked.offHandUntracked != nullptr,
                }, pool, baseObj->Is(RE::FormType::Weapon), equippedSlot);
                switch (target) {
                case Core::UntrackedCraftingTarget::MissingHand:
                    reason = "고른 손에서 기록 없는 장비를 찾지 못했습니다.";
                    return std::nullopt;
                case Core::UntrackedCraftingTarget::MissingSlot:
                    reason = "고른 칸에서 기록 없는 장비를 찾지 못했습니다.";
                    return std::nullopt;
                case Core::UntrackedCraftingTarget::Missing:
                    reason = "가방에서 기록 없는 대상 장비를 찾지 못했습니다.";
                    return std::nullopt;
                case Core::UntrackedCraftingTarget::PlainStack: break;  // nullptr로 일반 스택에서 한 개를 분리한다.
                case Core::UntrackedCraftingTarget::BagExtra: targetExtra = untracked.bagUntracked; break;
                case Core::UntrackedCraftingTarget::Worn: targetExtra = untracked.wornUntracked; break;
                case Core::UntrackedCraftingTarget::MainHand: targetExtra = untracked.mainHandUntracked; break;
                case Core::UntrackedCraftingTarget::OffHand: targetExtra = untracked.offHandUntracked; break;
                }
            }

            std::optional<Core::Gen1ItemRecord> working;
            bool newRecord = false;
            if (existingKey.IsValid()) {
                working = ItemTracker::FindGen1ByKey(existingKey, baseFormId);
            }
            if (!working) {
                // 결정 358: 기록이 없으면 처음 화폐를 쓰는 미추적 장비로 본다(유배자 레벨, 곡선 베이스).
                if (!ItemTracker::HasGen1TrackingSpace()) {
                    reason = "장비 기록 공간이 가득 차 새 장비에 화폐를 쓸 수 없습니다.";
                    return std::nullopt;
                }
                const auto exileLevel = std::clamp<std::uint32_t>(SaveLoad::GetStateCopy().exileLevel, 1, Core::kMaxExileLevel);
                std::scoped_lock lock(g_rngMutex);
                if (dryRun) {
                    auto previewRng = g_rng;
                    working = Core::MakeGen1UntrackedRecord(*g_gen1ItemPack, category.family, category.defence, exileLevel, previewRng);
                } else {
                    working = Core::MakeGen1UntrackedRecord(*g_gen1ItemPack, category.family, category.defence, exileLevel, g_rng);
                }
                newRecord = true;
            }
            if (!working) {
                const auto family = category.family;
                const bool jewellery = family == Core::Gen1ItemFamily::Amulet || family == Core::Gen1ItemFamily::Ring ||
                    family == Core::Gen1ItemFamily::Belt || family == Core::Gen1ItemFamily::Jewel;
                reason = jewellery ? "감정하지 않은 장신구에는 화폐를 쓸 수 없습니다. 봉인 토큰으로 감정한 장신구만 됩니다."
                                        : "이 장비에 맞는 PoE2 베이스가 없습니다.";
                return std::nullopt;
            }

            Core::Gen1CurrencyOptions options;
            options.equipped = IsWornExtra(targetExtra);
            options.questItem = IsQuestObjectInInventory(player, baseObj);
            return Gen1CurrencyTarget{targetExtra, existingKey, std::move(*working), options, newRecord};
        }
    }

    std::vector<std::vector<std::string_view>> GridProvider::PreviewGearCurrencies(RE::PlayerCharacter* player,
        std::span<const GridInvAPI::ItemKey> targets, std::span<const std::string_view> sourceIds)
    {
        std::vector<std::vector<std::string_view>> allowed(targets.size());
        if (targets.empty() || sourceIds.empty() || !Core::ActiveContentFeatures().crafting || !g_gen1ItemPack) return allowed;
        std::vector<const Core::Gen1CurrencyDefinition*> currencies;
        for (const auto id : sourceIds) {
            if (const auto* currency = g_gen1ItemPack->FindCurrency(id); currency && LookupGen1CurrencyForm(id))
                currencies.push_back(currency);
        }
        std::mt19937_64 previewRng;
        {
            std::scoped_lock lock(g_rngMutex);
            previewRng = g_rng;
        }
        struct CachedPreview
        {
            Core::Gen1ItemRecord record;
            bool equipped;
            bool questItem;
            std::size_t index;
        };
        std::vector<CachedPreview> cache;
        for (std::size_t i = 0; i < targets.size(); ++i) {
            const auto& key = targets[i];
            auto* base = RE::TESForm::LookupByID<RE::TESBoundObject>(key.base);
            const auto category = EquipmentSync::ClassifyGen1Equipment(base);
            if (!category || !ItemTracker::CanTrackGen1BaseForm(key.base)) continue;
            if (category->family == Core::Gen1ItemFamily::Jewel &&
                !ItemTracker::FindGen1ByKey({player->GetFormID(), key.uid}, key.base)) continue;

            std::string reason;
            auto target = PrepareGen1CurrencyTarget(player, base, *category, key.uid,
                Core::UntrackedCraftingPool::Unnumbered, true, reason);
            if (!target) continue;
            // The source currencies and RNG are fixed for this scan. Compare the
            // full record and the same options passed to the panel's core preview.
            const auto same = std::ranges::find_if(cache, [&](const CachedPreview& preview) {
                return preview.equipped == target->options.equipped && preview.questItem == target->options.questItem &&
                    preview.record == target->record;
            });
            if (same != cache.end()) {
                allowed[i] = allowed[same->index];
                continue;
            }
            for (const auto* currency : currencies) {
                if (Core::ApplyGen1Currency(*g_gen1ItemPack, *currency, target->record, previewRng, target->options, true) ==
                    Core::Gen1CurrencyResult::Applied) allowed[i].push_back(currency->id);
            }
            cache.push_back({std::move(target->record), target->options.equipped, target->options.questItem, i});
        }
        return allowed;
    }

    CraftActionResult CraftingRuntime::ApplyGen1CurrencyToItem(
        std::string_view currencyId,
        RE::FormID baseFormId,
        std::uint16_t uniqueId,
        Core::UntrackedCraftingPool pool,
        bool dryRun,
        std::optional<Core::EquipSlot> equippedSlot)
    {
        using Action = Core::Gen1CurrencyAction;
        using Result = Core::Gen1CurrencyResult;
        CraftActionResult res;
        // 결정 362·370: UI 게이트(AllowsGearCommand)를 거치지 않는 호출도 막는 이중 방어.
        if (!Core::ActiveContentFeatures().crafting) {
            res.message = "화폐 제작은 아직 열리지 않았습니다.";
            return res;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_gen1ItemPack) {
            res.message = "세대 1 아이템 데이터가 아직 준비되지 않았습니다.";
            return res;
        }
        const auto* currency = g_gen1ItemPack->FindCurrency(currencyId);
        if (!currency) {
            res.message = "알 수 없는 화폐입니다.";
            return res;
        }
        if (currency->action == Action::Identify || currency->action == Action::Jeweller || currency->action == Action::Regret) {
            res.message = std::string(Core::Gen1CurrencyResultText(Result::Unsupported, currency->action));
            return res;
        }
        const std::string currencyName = currency->nameKo.value_or(currency->nameEn);
        auto* currencyForm = LookupGen1CurrencyForm(currencyId);
        if (!currencyForm) {
            res.message = currencyName + "의 게임 폼을 찾지 못했습니다.";
            return res;
        }
        auto* baseObj = RE::TESForm::LookupByID<RE::TESBoundObject>(baseFormId);
        if (!baseObj) {
            res.message = "대상 장비를 찾을 수 없습니다.";
            return res;
        }
        const auto category = EquipmentSync::ClassifyGen1Equipment(baseObj);
        if (!category) {
            res.message = "PoE 장비로 쓰지 않는 물건입니다.";
            return res;
        }
        if (!ItemTracker::CanTrackGen1BaseForm(baseFormId)) {
            res.message = "기록할 수 없는 장비입니다.";
            return res;
        }

        const bool jewel = category->family == Core::Gen1ItemFamily::Jewel;
        if (!SaveLoad::RunSerializedTransaction([&]() {
            if (jewel && !ItemTracker::FindGen1ByKey({ player->GetFormID(), uniqueId }, baseFormId)) {
                const bool unidentified = uniqueId
                    ? ItemTracker::FindExtraListByKey(player, baseObj, { player->GetFormID(), uniqueId }) != nullptr
                    : UniqueIdUtil::CountRemovablePlainItems(player, baseObj) > 0;
                res.message = unidentified ? JewelText::unidentified : kMissingBagJewel;
                return;
            }
            if (CountBoundObjectInInventory(player, currencyForm) < 1) {
                res.message = currencyName + "이(가) 부족합니다.";
                return;
            }

            auto target = PrepareGen1CurrencyTarget(player, baseObj, *category, uniqueId,
                pool, dryRun, res.message, equippedSlot);
            if (!target) return;
            const auto existingKey = target->key;
            auto* targetExtra = target->extra;
            auto* working = &target->record;
            const auto& options = target->options;
            const bool newRecord = target->newRecord;
            // 고유는 P5-5에서 들어온다. 그 전에는 후보가 없어 기회의 오브는 "고유 없음"으로 거절된다(P5 계획 4.7).
            Result result;
            {
                std::scoped_lock lock(g_rngMutex);
                result = Core::ApplyGen1Currency(*g_gen1ItemPack, *currency, *working, g_rng, options, dryRun);
            }
            if (result == Result::Destroyed) {
                // 고유 후보를 넘기지 않으므로 나올 수 없다. 파괴(확인 창·개체 삭제)는 P5-5에서 고유와 함께 연다.
                SKSE::log::error("CraftingRuntime: {} returned Destroyed without unique candidates.", currency->id);
                res.message = "기회의 오브 파괴는 아직 열리지 않았습니다.";
                return;
            }
            if (result != Result::Applied) {
                res.message = std::string(Core::Gen1CurrencyResultText(result, currency->action));
                return;
            }
            if (!Core::ValidateGen1ItemRecord(*working) || !Core::ValidateGen1ItemAgainstPack(*g_gen1ItemPack, *working)) {
                res.message = "제작 결과가 올바르지 않아 취소했습니다.";
                return;
            }
            if (dryRun) {
                res.ok = true;
                res.resultBaseFormId = baseFormId;
                res.resultKey = existingKey;
                res.message = currencyName + "을(를) 쓸 수 있습니다.";
                return;
            }

            // 성공 판정 뒤에만 화폐 1 차감 → 고유 ID 보장(스택이면 1개 분리) → 기록 저장. 도중에 멈추면 화폐를 되돌린다.
            const auto spent = SpendCurrencyOnEquipment(player, currencyForm, baseObj, targetExtra, existingKey,
                [&](const Core::InventoryItemKey& key) {
                    return ItemTracker::UpsertGen1(key, baseFormId, *working, false, newRecord);
                });
            if (spent.stoppedAt != Core::CurrencySpendStep::Done) {
                res.message = CurrencySpendFailureText(spent, currencyName);
                return;
            }
            const auto& finalKey = spent.key;
            ItemDisplayNameRuntime::RefreshEquipment(player, finalKey);
            GridProvider::Invalidate();
            const auto* base = g_gen1ItemPack->FindBase(working->baseId);
            res.ok = true;
            res.resultBaseFormId = baseFormId;
            res.resultKey = finalKey;
            res.resultGen1Record = *working;
            res.message = currencyName + " 사용: " + (base ? base->nameKo.value_or(base->nameEn) : working->baseId);
        }, jewel)) res.message = SaveLoad::kGearPending;

        if (res.ok && !dryRun) {
            EquipmentSync::RefreshFromPlayerNow();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::ApplyOrbToItem(
        Core::CurrencyKind orb,
        RE::FormID baseFormId,
        std::uint16_t uniqueId,
        bool preferEquipped)
    {
        CraftActionResult res;
        // 결정 362·370: UI 게이트(AllowsGearCommand)를 거치지 않는 호출도 막는 이중 방어.
        const auto features = Core::ActiveContentFeatures();
        if (!features.crafting) {
            res.message = "화폐 제작은 아직 열리지 않았습니다.";
            return res;
        }
        // 세대 1은 세대 1 화폐(ApplyGen1CurrencyToItem)만 쓴다. PoE1 오브 경로가 세대 1 장비를 고치지 않게 막는다.
        if (g_gen1ItemPack) {
            res.message = "세대 1에서는 PoE1 오브를 쓰지 않습니다.";
            return res;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_itemData || !g_itemData->IsLoaded()) {
            res.message = "아이템 데이터가 아직 준비되지 않았습니다.";
            return res;
        }
        auto* baseObj = RE::TESForm::LookupByID<RE::TESBoundObject>(baseFormId);
        if (!baseObj) {
            res.message = "대상 장비를 찾을 수 없습니다.";
            return res;
        }

        auto* weap = baseObj->As<RE::TESObjectWEAP>();
        auto* armor = baseObj->As<RE::TESObjectARMO>();
        auto* misc = baseObj->As<RE::TESObjectMISC>();
        if (!weap && !armor && !misc) {
            res.message = "무기, 방어구, 허리띠 또는 주얼에만 오브를 사용할 수 있습니다.";
            return res;
        }

        Core::TokenSlotGroup slotGroup = Core::TokenSlotGroup::OneHandWeapon;
        Core::DefenseSubtype defSub = Core::DefenseSubtype::None;
        bool isAmulet = false;
        std::uint8_t jewelColor = 0;
        std::uint8_t mapTier = 0;
        const Core::BeltBaseDef* beltDef = nullptr;
        std::string wTag;
        if (weap) {
            slotGroup = EquipmentSync::IsTwoHandedWeapon(weap)
                ? Core::TokenSlotGroup::TwoHandOrRangedWeapon
                : Core::TokenSlotGroup::OneHandWeapon;
            wTag = EquipmentSync::ClassifyWeaponTag(weap);
        } else if (armor) {
            const auto slotOpt = EquipmentSync::ClassifyArmorEquipSlot(armor);
            if (!slotOpt.has_value()) {
                res.message = "PoE 어픽스 적용 대상이 아닌 외형 장비입니다.";
                return res;
            }
            slotGroup = EquipmentSync::EquipSlotToTokenGroup(*slotOpt, false);
            defSub = EquipmentSync::ClassifyDefenseSubtype(armor);
            isAmulet = (*slotOpt == Core::EquipSlot::Amulet);
        } else {
            const auto localId = FormIds::ResolveLocalFormIdIfOurs(misc->GetFormID());
            if (FormIds::IsBeltBaseLocalFormId(localId)) {
                slotGroup = Core::TokenSlotGroup::Belt;
                beltDef = g_itemData->FindBeltByLocalFormId(localId);
            } else if (const auto jColor = FormIds::JewelColorFromLocalFormId(localId); jColor.has_value()) {
                slotGroup = Core::TokenSlotGroup::Jewel;
                jewelColor = *jColor;
            } else if (const auto mTier = FormIds::MapTierFromLocalFormId(localId); mTier.has_value()) {
                // 지도 아이템 제작은 지도 기능이 켜졌을 때만(결정 362: crafting에서 지도 아이템 제외).
                if (!Core::AllowsMapItemCrafting(features)) {
                    res.message = "지도 아이템 제작은 아직 열리지 않았습니다.";
                    return res;
                }
                slotGroup = Core::TokenSlotGroup::Map;
                mapTier = *mTier;
            } else {
                res.message = "PoE 어픽스를 부여할 수 없는 일반 소지품입니다.";
                return res;
            }
        }

        SaveLoad::RunSerializedTransaction([&]() {
            auto* orbForm = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CurrencyLocalFormId(orb));
            if (!orbForm || CountCurrency(player, orb) < 1) {
                res.message = "선택한 화폐 오브가 부족합니다.";
                return;
            }

            const RE::FormID playerId = player->GetFormID();
            RE::ExtraDataList* targetExtra = nullptr;
            Core::InventoryItemKey existingKey{};

            if (uniqueId != 0) {
                existingKey = Core::InventoryItemKey{ playerId, uniqueId };
                targetExtra = ItemTracker::FindExtraListByKey(player, baseObj, existingKey);
                if (!targetExtra) {
                    res.message = "인벤토리에서 대상 아이템 개체를 찾지 못했습니다.";
                    return;
                }
            } else {
                // 검수 C1: 미추적(ExtraUniqueID 없음) 수량만 검증해 추적 중인 희귀 장비 오삭제를 원천 차단
                const auto untracked = InspectUntrackedItems(player, baseObj);
                if (untracked.untrackedTotal < 1) {
                    res.message = "인벤토리에서 미제작 일반 대상 아이템을 찾지 못했습니다.";
                    return;
                }
                if (preferEquipped && untracked.wornUntracked) {
                    targetExtra = untracked.wornUntracked;
                } else if (!preferEquipped) {
                    // 가방 미추적 개체 우선(plain 스택이면 nullptr로 1개 분리), 없을 때만 착용 미추적 개체 사용
                    if (untracked.hasPlainStack) {
                        targetExtra = nullptr;
                    } else if (untracked.bagUntracked) {
                        targetExtra = untracked.bagUntracked;
                    } else {
                        targetExtra = untracked.wornUntracked;
                    }
                } else {
                    targetExtra = untracked.hasPlainStack ? nullptr : untracked.bagUntracked;
                }
            }

            const auto st = SaveLoad::GetStateCopy();
            const std::uint32_t defaultItemLevel = (slotGroup == Core::TokenSlotGroup::Map && mapTier > 0)
                ? Core::MapSystem::MonsterLevelForTier(mapTier)
                : std::clamp<std::uint32_t>(st.exileLevel, 1, Core::kMaxExileLevel);
            Core::PoEItemRecord working;
            if (existingKey.IsValid()) {
                if (const auto found = ItemTracker::FindByKey(existingKey)) {
                    working = *found;
                    if (slotGroup == Core::TokenSlotGroup::Map && mapTier > 0) {
                        working.slotGroup = Core::TokenSlotGroup::Map;
                        working.itemLevel = defaultItemLevel;
                    }
                } else {
                    working.baseFormId = baseFormId;
                    working.rarity = Core::ItemRarity::Normal;
                    working.itemLevel = defaultItemLevel;
                    working.slotGroup = slotGroup;
                    working.defenseSubtype = defSub;
                    working.isAmulet = isAmulet;
                    working.jewelColor = jewelColor;
                    working.weaponTag = wTag;
                }
            } else {
                working.baseFormId = baseFormId;
                working.rarity = Core::ItemRarity::Normal;
                working.itemLevel = defaultItemLevel;
                working.slotGroup = slotGroup;
                working.defenseSubtype = defSub;
                working.isAmulet = isAmulet;
                working.jewelColor = jewelColor;
                working.weaponTag = wTag;
            }

            if (beltDef && working.uniqueId.empty() && working.implicitAffixes.empty()) {
                std::scoped_lock lock(g_rngMutex);
                working.implicitAffixes = Core::ItemCrafting::RollBeltImplicits(*beltDef, *g_itemData, g_rng);
            }

            const auto itemTags = Core::ItemData::BuildItemTags(
                working.slotGroup, working.defenseSubtype, working.weaponTag, working.isAmulet, working.jewelColor);

            Core::CraftOutcome outcome;
            {
                std::scoped_lock lock(g_rngMutex);
                outcome = Core::ItemCrafting::ApplyOrb(orb, working, itemTags, *g_itemData, g_rng);
            }
            if (!outcome.IsOk()) {
                res.message = outcome.message;
                return;  // 실패 시 오브 차감 0!
            }

            // 성공 시에만 오브 1 차감 → UID 보장(필요 시 스택 1개 분리) → ItemTracker 갱신
            const auto spent = SpendCurrencyOnEquipment(player, orbForm, baseObj, targetExtra, existingKey,
                [&](const Core::InventoryItemKey& key) {
                    // 검수 M1: Scouring 후에도 itemLevel 보존을 위해 Normal 상태로 ItemTracker에 유지
                    ItemTracker::Upsert(key, working, false);
                    return true;
                });
            if (spent.stoppedAt != Core::CurrencySpendStep::Done) {
                res.message = CurrencySpendFailureText(spent, "화폐 오브");
                return;
            }
            const auto& finalKey = spent.key;

            res.ok = true;
            res.resultBaseFormId = baseFormId;
            res.resultKey = finalKey;
            res.resultRecord = working;
            res.message = outcome.message;
        });

        if (res.ok) {
            EquipmentSync::RefreshFromPlayerNow();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::ApplyGen1JewellerToGem(
        std::string_view currencyId,
        std::uint8_t slotIndex,
        std::uint64_t childInstanceId,
        Core::InventoryItemKey bagGemKey,
        bool dryRun)
    {
        CraftActionResult res;
        if (!Core::ActiveContentFeatures().crafting) {
            res.message = "쥬얼러 오브 사용은 아직 열리지 않았습니다.";
            return res;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_gen1ItemPack || !g_dataPack || !g_dataPack->IsLoaded()) {
            res.message = "젬 데이터가 준비되지 않았습니다.";
            return res;
        }
        const auto* currency = g_gen1ItemPack->FindCurrency(currencyId);
        if (!currency || currency->action != Core::Gen1CurrencyAction::Jeweller || !currency->targetSockets) {
            res.message = std::string(Core::Gen1JewellerResultText(Core::Gen1JewellerResult::InvalidCurrency));
            return res;
        }
        const std::string currencyName = currency->nameKo.value_or(currency->nameEn);
        auto* currencyForm = LookupGen1CurrencyForm(currencyId);
        if (!currencyForm) {
            res.message = currencyName + "의 게임 폼을 찾지 못했습니다.";
            return res;
        }
        const bool bagTarget = bagGemKey.IsValid();
        if (!bagTarget && slotIndex >= Core::kSkillSlotCount) {
            res.message = "잘못된 스킬 칸입니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            if (CountBoundObjectInInventory(player, currencyForm) < 1) {
                res.message = currencyName + "이(가) 부족합니다.";
                return;
            }
            const auto generation = SaveLoad::WorldGemGeneration();
            // 젬 종류: 원본 주문은 주문, 그 밖은 실행 가능한 세대 1 젬 정의에서. 원본 공격·모르는 젬은 Unknown(거절).
            const auto classify = [&](const Core::GemInstance& gem) -> std::optional<Core::GemKind> {
                if (Core::IsNativeSpellId(gem.gemId)) {
                    return Core::GemKind::Spell;
                }
                if (Core::IsNativeBindingId(gem.gemId)) {
                    return Core::GemKind::Unknown;
                }
                const auto* def = g_dataPack->FindGem(gem.gemId, generation);
                // 보조 젬은 혼자 실행되지 않을 뿐 쓸 수 있는 젬이다. 거절과 그 까닭은 쥬얼러 규칙이 정한다.
                if (!(def && def->isSupport) && !Core::GemForms::AllowsExecution(generation, gem.gemId)) {
                    res.message = std::string(Core::GemForms::UseReasonText(Core::GemForms::ClassifyUse(generation, gem.gemId).reason));
                    return std::nullopt;
                }
                return def ? def->kind : Core::GemKind::Unknown;
            };

            Core::GemInstance target;
            Core::Gen1JewellerTarget context;
            PersistentState working;
            if (bagTarget) {
                const auto peeked = GemInventory::PeekPlayerTrackedGem(player, bagGemKey);
                if (!peeked) {
                    res.message = "가방에서 대상 젬을 찾지 못했습니다.";
                    return;
                }
                target = *peeked;
                const auto kind = classify(target);
                if (!kind) {
                    return;
                }
                context.kind = *kind;
            } else {
                working = SaveLoad::GetStateCopy();
                const auto& slot = working.slots[slotIndex];
                if (!slot.occupied) {
                    res.message = "그 칸에 젬이 없습니다.";
                    return;
                }
                if (childInstanceId == 0) {
                    target = slot.gem;
                    const auto kind = classify(target);
                    if (!kind) {
                        return;
                    }
                    context.kind = *kind;
                } else {
                    const auto child = std::ranges::find(slot.gem.socketedGems, childInstanceId, &Core::GemInstance::instanceId);
                    if (child == slot.gem.socketedGems.end()) {
                        res.message = "칸 안에서 대상 젬을 찾지 못했습니다.";
                        return;
                    }
                    target = *child;
                    const auto rootKind = classify(slot.gem);
                    if (!rootKind) {
                        return;
                    }
                    const auto childKind = classify(target);
                    if (!childKind) {
                        return;
                    }
                    context = Core::Gen1JewellerTarget::Socketed(*childKind);
                }
            }

            const auto outcome = Core::ApplyGen1Jeweller(target, context, *currency->targetSockets, dryRun);
            if (outcome != Core::Gen1JewellerResult::Applied) {
                res.message = std::string(Core::Gen1JewellerResultText(outcome));
                return;
            }
            if (dryRun) {
                res.ok = true;
                res.message = std::format("{}을(를) 쓸 수 있습니다(보조 소켓 {}칸).", currencyName, *currency->targetSockets);
                return;
            }

            const auto debited = -ChangeGen1IdentificationCost(player, currencyForm, -1);
            if (debited != 1) {
                if (!RestoreGen1IdentificationDebit(player, currencyForm, debited)) {
                    SKSE::log::error("CraftingRuntime: {} debit could not be restored ({}).", currency->id, debited);
                    res.message = currencyName + " 차감에 실패했고 차감된 화폐를 모두 돌려주지 못했습니다.";
                } else {
                    res.message = currencyName + " 차감에 실패했습니다.";
                }
                return;
            }
            if (bagTarget) {
                if (!GemInventory::SetPlayerTrackedGemSockets(player, bagGemKey, target.socketCount)) {
                    const bool refunded = RestoreGen1IdentificationDebit(player, currencyForm, debited);
                    res.message = refunded ? "젬 기록을 바꾸지 못해 화폐를 되돌렸습니다." : "젬 기록을 바꾸지 못했고 화폐를 돌려주지 못했습니다.";
                    return;
                }
            } else {
                // C-30: 바꾼 칸의 루트 젬 소켓 수만 병합한다(메타에 담긴 자식은 위에서 거절됨).
                SaveLoad::UpdateState([&](PersistentState& st) {
                    st.slots[slotIndex].gem.socketCount = target.socketCount;
                });
            }
            res.ok = true;
            res.message = std::format("{} 사용: 보조 소켓 {}칸.", currencyName, target.socketCount);
        });

        if (res.ok && !dryRun) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::ApplyJewellerToGem(
        std::uint8_t slotIndex,
        std::uint64_t triggeredSpellInstanceId)
    {
        CraftActionResult res;
        if (!Core::ActiveContentFeatures().crafting) {
            res.message = "쥬얼러 오브 사용은 아직 열리지 않았습니다.";
            return res;
        }
        // 세대 1은 하위·상위·완벽 쥬얼러(ApplyGen1JewellerToGem)만 쓴다. 세대 0 잔재(발동 젬 안 주문 허용 등)를 막는다.
        if (g_gen1ItemPack) {
            res.message = "세대 1에서는 하위·상위·완벽 쥬얼러 오브를 씁니다.";
            return res;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_dataPack || !g_dataPack->IsLoaded()) {
            res.message = "젬 데이터가 준비되지 않았습니다.";
            return res;
        }
        if (slotIndex >= Core::kSkillSlotCount) {
            res.message = "잘못된 스킬 슬롯입니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            if (CountCurrency(player, Core::CurrencyKind::Jeweller) < 1) {
                res.message = "쥬얼러 오브가 부족합니다.";
                return;
            }

            // 검수 C2: 사본에서 먼저 검증·적용 → 오브 차감 성공 확인 → 성공 시에만 g_state 커밋
            PersistentState working = SaveLoad::GetStateCopy();
            auto& slot = working.slots[slotIndex];
            if (!slot.occupied) {
                res.message = "해당 슬롯에 장착된 젬이 없습니다.";
                return;
            }
            Core::GemInstance* targetGem = &slot.gem;
            if (triggeredSpellInstanceId != 0) {
                targetGem = nullptr;
                for (auto& child : slot.gem.socketedGems) {
                    if (child.instanceId == triggeredSpellInstanceId) {
                        targetGem = &child;
                        break;
                    }
                }
                if (!targetGem) {
                    res.message = "발동 젬 안에서 대상 주문 젬을 찾지 못했습니다.";
                    return;
                }
                // 메타 젬에 담긴 원본 주문은 소켓을 가질 수 없다(P0 계약 4.1: 레벨 1·경험치 0·소켓 0·자식 0).
                if (Core::IsNativeBindingId(targetGem->gemId)) {
                    res.message = "메타 젬에 담긴 스카이림 원본 주문에는 쥬얼러 오브를 쓸 수 없습니다.";
                    return;
                }
            }
            const auto gemGeneration = SaveLoad::WorldGemGeneration();
            Core::GemKind kind = Core::GemKind::Unknown;
            if (gemGeneration >= 1 && Core::IsNativeSpellId(targetGem->gemId)) {
                kind = Core::GemKind::Spell;
            } else {
                if (!Core::GemForms::AllowsExecution(gemGeneration, targetGem->gemId)) {
                    res.message = std::string(Core::GemForms::UseReasonText(
                        Core::GemForms::ClassifyUse(gemGeneration, targetGem->gemId).reason));
                    return;
                }
                const auto* def = g_dataPack->FindGem(targetGem->gemId, gemGeneration);
                kind = def ? def->kind : Core::GemKind::Unknown;
            }
            const auto out = Core::ItemCrafting::ApplyJewellerToGem(*targetGem, kind);
            if (!out.IsOk()) {
                res.message = out.message;
                return;
            }

            if (!ConsumeCurrency(player, Core::CurrencyKind::Jeweller, 1)) {
                res.message = "쥬얼러 오브 차감에 실패했습니다.";
                return;
            }
            // C-30: 변경한 스킬 슬롯만 필드 단위로 병합
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.slots[slotIndex] = working.slots[slotIndex];
            });
            res.ok = true;
            res.message = out.message;
        });

        if (res.ok) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    Core::PassiveTreeOpResult CraftingRuntime::RefundPassiveNodeWithRegret(std::uint32_t nodeId,
        Core::InventoryItemKey* returnedKey, std::optional<std::uint32_t> expectedCost)
    {
        Core::PassiveTreeOpResult res;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_treeData || !g_treeData->IsLoaded() || !g_config) {
            res.message = "패시브 트리 데이터가 준비되지 않았습니다.";
            return res;
        }

        // 검수 C2: 사본 검증 → 오브 차감 성공 확인 → 성공 시에만 g_state 커밋 + unallocatedPassivePoints 동기화
        if (!SaveLoad::RunSerializedTransaction([&]() {
            const auto availOrbs = static_cast<std::uint32_t>(std::max<std::int32_t>(
                0, CountCurrency(player, Core::CurrencyKind::Regret)));
            PersistentState working = SaveLoad::GetStateCopy();
            res = Core::PassiveTree::RefundNode(
                *g_treeData, working.tree, nodeId, working.exileLevel, *g_config, availOrbs, working.atlas.completedTierMask);
            if (!res.ok) {
                return;
            }
            // Compare the committed price on the working copy before any inventory effects.
            if (expectedCost && *expectedCost != res.regretOrbsConsumed) {
                res = { false, "노드 회수 비용이 달라졌습니다. 다시 확인해 주세요." };
                return;
            }
            if (res.regretOrbsConsumed > 0 &&
                !ConsumeCurrency(player, Core::CurrencyKind::Regret, static_cast<std::int32_t>(res.regretOrbsConsumed))) {
                res = { false, "후회의 오브 차감에 실패해 회수를 취소했습니다.", 0, 0 };
                return;
            }
            // 5단계(결정 164) + 검수 C4: 회수된 소켓 노드에 주얼이 꽂혀 있으면 반환 성공 시에만 제거(실패 시 PostLoadInit 재시도용 보존)
            if (auto jIt = working.socketedJewels.find(nodeId); jIt != working.socketedJewels.end()) {
                if (TryReturnJewelToInventory(player, jIt->second)) {
                    working.socketedJewels.erase(jIt);
                } else {
                    SKSE::log::warn("CraftingRuntime: failed to return jewel from refunded socket node {}; kept in map for retry.", nodeId);
                }
            }
            Core::ReturnGen1SocketedJewels(working.gen1SocketedJewels,
                [&](auto id) { return !Core::PassiveTree::IsAllocatedJewelSocket(*g_treeData, working.tree, id); },
                [&](const auto& socket) {
                    const auto grant = GiveGen1Jewel(player, socket.item);
                    if (returnedKey && socket.nodeId == nodeId) *returnedKey = grant.action.resultKey;
                    return grant.delivery;
                });
            const auto avail = Core::PassiveTree::ComputeAvailableNormalPoints(
                *g_treeData, working.tree, working.exileLevel, *g_config, working.atlas.completedTierMask);
            const auto newUnalloc = static_cast<std::uint32_t>(std::max<std::int32_t>(0, avail));
            // C-30: 트리·주얼·미배분 포인트만 필드 단위로 병합
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.tree = std::move(working.tree);
                st.socketedJewels = std::move(working.socketedJewels);
                st.gen1SocketedJewels = std::move(working.gen1SocketedJewels);
                st.unallocatedPassivePoints = newUnalloc;
            });
        }, true)) return { false, SaveLoad::kGearPending, 0, 0 };

        if (res.ok) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    Core::PassiveTreeOpResult CraftingRuntime::RefundAllPassivesWithRegret(
        bool ascendancyOnly, std::optional<std::uint32_t> expectedCost)
    {
        Core::PassiveTreeOpResult res;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_treeData || !g_treeData->IsLoaded() || !g_config) {
            res.message = "패시브 트리 데이터가 준비되지 않았습니다.";
            return res;
        }

        if (!SaveLoad::RunSerializedTransaction([&]() {
            const auto availOrbs = static_cast<std::uint32_t>(std::max<std::int32_t>(
                0, CountCurrency(player, Core::CurrencyKind::Regret)));
            PersistentState working = SaveLoad::GetStateCopy();
            res = Core::PassiveTree::RefundAll(
                *g_treeData, working.tree, ascendancyOnly, working.exileLevel, *g_config, availOrbs, working.atlas.completedTierMask);
            if (!res.ok) {
                return;
            }
            // Compare the committed price on the working copy before any inventory effects.
            if (expectedCost && *expectedCost != res.regretOrbsConsumed) {
                res = { false, "전체 회수 비용이 달라졌습니다. 다시 확인해 주세요." };
                return;
            }
            if (res.regretOrbsConsumed > 0 &&
                !ConsumeCurrency(player, Core::CurrencyKind::Regret, static_cast<std::int32_t>(res.regretOrbsConsumed))) {
                res = { false, "후회의 오브 차감에 실패해 회수를 취소했습니다.", 0, 0 };
                return;
            }
            // 5단계(결정 164) + 검수 C4: 전체 회수로 해제된 소켓 주얼은 반환 성공 시에만 제거
            for (auto it = working.socketedJewels.begin(); it != working.socketedJewels.end(); ) {
                if (!working.tree.IsAllocated(it->first)) {
                    if (TryReturnJewelToInventory(player, it->second)) {
                        it = working.socketedJewels.erase(it);
                    } else {
                        SKSE::log::warn("CraftingRuntime: failed to return jewel from refunded socket node {}; kept for retry.", it->first);
                        ++it;
                    }
                } else {
                    ++it;
                }
            }
            Core::ReturnGen1SocketedJewels(working.gen1SocketedJewels,
                [&](auto id) { return !Core::PassiveTree::IsAllocatedJewelSocket(*g_treeData, working.tree, id); },
                [&](const auto& socket) { return GiveGen1Jewel(player, socket.item).delivery; });
            const auto avail = Core::PassiveTree::ComputeAvailableNormalPoints(
                *g_treeData, working.tree, working.exileLevel, *g_config, working.atlas.completedTierMask);
            const auto newUnalloc = static_cast<std::uint32_t>(std::max<std::int32_t>(0, avail));
            // C-30: 트리·주얼·미배분 포인트만 필드 단위로 병합
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.tree = std::move(working.tree);
                st.socketedJewels = std::move(working.socketedJewels);
                st.gen1SocketedJewels = std::move(working.gen1SocketedJewels);
                st.unallocatedPassivePoints = newUnalloc;
            });
        }, true)) return { false, SaveLoad::kGearPending, 0, 0 };

        if (res.ok) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    Core::PassiveTreeOpResult CraftingRuntime::SelectMasteryWithRegret(
        std::uint32_t masteryNodeId,
        std::uint32_t effectId)
    {
        Core::PassiveTreeOpResult res;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_treeData || !g_treeData->IsLoaded() || !g_config) {
            res.message = "패시브 트리 데이터가 준비되지 않았습니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            const auto availOrbs = static_cast<std::uint32_t>(std::max<std::int32_t>(
                0, CountCurrency(player, Core::CurrencyKind::Regret)));
            PersistentState working = SaveLoad::GetStateCopy();
            res = Core::PassiveTree::SelectMastery(
                *g_treeData, working.tree, masteryNodeId, effectId, working.exileLevel, *g_config, availOrbs, working.atlas.completedTierMask);
            if (!res.ok) {
                return;
            }
            if (res.regretOrbsConsumed > 0 &&
                !ConsumeCurrency(player, Core::CurrencyKind::Regret, static_cast<std::int32_t>(res.regretOrbsConsumed))) {
                res = { false, "후회의 오브 차감에 실패해 마스터리 교체를 취소했습니다.", 0, 0 };
                return;
            }
            const auto avail = Core::PassiveTree::ComputeAvailableNormalPoints(
                *g_treeData, working.tree, working.exileLevel, *g_config, working.atlas.completedTierMask);
            const auto newUnalloc = static_cast<std::uint32_t>(std::max<std::int32_t>(0, avail));
            // C-30: 트리·주얼·미배분 포인트만 필드 단위로 병합
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.tree = working.tree;
                st.socketedJewels = working.socketedJewels;
                st.unallocatedPassivePoints = newUnalloc;
            });
        });

        if (res.ok) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::EquipVirtualRing2(RE::FormID baseFormId, std::uint16_t uniqueId)
    {
        if (GridProvider::UsesEngineRings()) return {false, "Grid 인벤토리에서 두 번째 반지를 장착하세요."};
        CraftActionResult res;
        if (!Core::ActiveContentFeatures().crafting || !Core::ActiveContentFeatures().virtualSlots) {
            res.message = "두 번째 반지 칸은 아직 열리지 않았습니다.";
            return res;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* armor = RE::TESForm::LookupByID<RE::TESObjectARMO>(baseFormId);
        if (!player || !IsArmorPlayable(armor) ||
            EquipmentSync::ClassifyArmorEquipSlot(armor) != Core::EquipSlot::Ring1) {
            res.message = "반지2 칸에는 착용 가능한 반지 장비만 지정할 수 있습니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            const RE::FormID playerId = player->GetFormID();
            const auto gearMeta = EquipmentSync::GetCurrentGearMeta();
            const auto ring1Key = gearMeta[static_cast<std::size_t>(Core::EquipSlot::Ring1)].key;

            Core::InventoryItemKey finalKey{};
            if (uniqueId != 0) {
                finalKey = Core::InventoryItemKey{ playerId, uniqueId };
                auto* extra = ItemTracker::FindExtraListByKey(player, armor, finalKey);
                if (!extra) {
                    res.message = "가방에서 해당 반지 개체를 찾지 못했습니다.";
                    return;
                }
                if (extra->HasType<RE::ExtraWorn>() || extra->HasType<RE::ExtraWornLeft>() ||
                    (ring1Key.IsValid() && ring1Key == finalKey)) {
                    res.message = "반지1에 이미 착용 중인 반지는 반지2에 중복 장착할 수 없습니다.";
                    return;
                }
                if (g_gen1ItemPack) {
                    const auto record = ItemTracker::FindGen1ByKey(finalKey, baseFormId);
                    const auto* base = record ? g_gen1ItemPack->FindBase(record->baseId) : nullptr;
                    if (!base || base->family != Core::Gen1ItemFamily::Ring) {
                        res.message = "감정한 세대 1 반지만 반지2에 장착할 수 있습니다.";
                        return;
                    }
                }
            } else {
                if (g_gen1ItemPack) {
                    res.message = "감정한 세대 1 반지만 반지2에 장착할 수 있습니다.";
                    return;
                }
                const auto untracked = InspectUntrackedItems(player, armor);
                RE::ExtraDataList* targetExtra = nullptr;
                if (untracked.hasPlainStack) {
                    targetExtra = nullptr;
                } else if (untracked.bagUntracked) {
                    targetExtra = untracked.bagUntracked;
                } else {
                    // 바닐라 엔진이 부여한 ExtraUniqueID만 있고 ItemTracker 미등록·미착용인 여분 반지 허용
                    if (auto* changes = player->GetInventoryChanges(true); changes && changes->entryList) {
                        for (auto* entry : *changes->entryList) {
                            if (!entry || entry->object != armor || !entry->extraLists) continue;
                            for (auto* ex : *entry->extraLists) {
                                if (!ex || ex->HasType<RE::ExtraWorn>() || ex->HasType<RE::ExtraWornLeft>()) continue;
                                if (const auto* u = ex->GetByType<RE::ExtraUniqueID>(); u && u->baseID == playerId && u->uniqueID != 0) {
                                    const Core::InventoryItemKey cand{ playerId, u->uniqueID };
                                    if ((!ring1Key.IsValid() || ring1Key != cand) && !ItemTracker::FindByKey(cand).has_value()) {
                                        finalKey = cand;
                                        break;
                                    }
                                }
                            }
                            if (finalKey.IsValid()) break;
                        }
                    }
                    if (!finalKey.IsValid()) {
                        res.message = "반지1에 착용 중이지 않은 여분의 반지가 가방에 없습니다.";
                        return;
                    }
                }
                if (!finalKey.IsValid()) {
                    finalKey = ItemTracker::EnsureUniqueId(player, armor, targetExtra);
                }
                if (!finalKey.IsValid()) {
                    res.message = "반지2 고유 ID 부여에 실패했습니다.";
                    return;
                }
            }

            SaveLoad::UpdateState([&](PersistentState& st) {
                st.virtualRing2Key = finalKey;
                st.virtualRing2BaseFormId = baseFormId;
            });
            res.ok = true;
            res.resultBaseFormId = baseFormId;
            res.resultKey = finalKey;
            res.message = std::string(armor->GetName() ? armor->GetName() : "반지") + "을(를) 반지2 칸에 장착했습니다.";
        });

        if (res.ok) {
            EquipmentSync::RefreshFromPlayerNow();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::UnequipVirtualRing2()
    {
        if (GridProvider::UsesEngineRings()) return {false, "Grid 인벤토리에서 두 번째 반지를 해제하세요."};
        CraftActionResult res;
        SaveLoad::RunSerializedTransaction([&]() {
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.virtualRing2Key = {};
                st.virtualRing2BaseFormId = 0;
            });
            res.ok = true;
            res.message = "반지2 칸 장착을 해제했습니다.";
        });
        EquipmentSync::RefreshFromPlayerNow();
        return res;
    }

    CraftActionResult CraftingRuntime::EquipVirtualBelt(RE::FormID baseFormId, std::uint16_t uniqueId)
    {
        CraftActionResult res;
        if (!Core::ActiveContentFeatures().crafting || !Core::ActiveContentFeatures().virtualSlots) {
            res.message = "허리띠 칸은 아직 열리지 않았습니다.";
            return res;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* misc = RE::TESForm::LookupByID<RE::TESObjectMISC>(baseFormId);
        const auto localId = misc ? FormIds::ResolveLocalFormIdIfOurs(misc->GetFormID()) : 0;
        const auto gen1BaseId = Core::Gen1BeltBaseIdFromLocalFormId(localId);
        const bool validForm = g_gen1ItemPack ? gen1BaseId.has_value() : FormIds::IsBeltBaseLocalFormId(localId);
        if (!player || !misc || !validForm || !g_itemData || !g_itemData->IsLoaded()) {
            res.message = "허리띠 칸에는 유효한 허리띠만 장착할 수 있습니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            const RE::FormID playerId = player->GetFormID();
            Core::InventoryItemKey finalKey{};
            if (uniqueId != 0) {
                finalKey = Core::InventoryItemKey{ playerId, uniqueId };
                if (!ItemTracker::FindExtraListByKey(player, misc, finalKey)) {
                    res.message = "가방에서 해당 허리띠 개체를 찾지 못했습니다.";
                    return;
                }
                if (g_gen1ItemPack) {
                    const auto record = ItemTracker::FindGen1ByKey(finalKey, baseFormId);
                    if (!record || record->baseId != *gen1BaseId ||
                        !Core::ValidateGen1ItemAgainstPack(*g_gen1ItemPack, *record)) {
                        res.message = "감정한 세대 1 허리띠만 장착할 수 있습니다.";
                        return;
                    }
                }
            } else {
                if (g_gen1ItemPack) {
                    res.message = "감정한 세대 1 허리띠만 장착할 수 있습니다.";
                    return;
                }
                const auto untracked = InspectUntrackedItems(player, misc);
                if (untracked.untrackedTotal < 1) {
                    res.message = "가방에 장착할 일반 허리띠가 없습니다.";
                    return;
                }
                RE::ExtraDataList* targetExtra = untracked.hasPlainStack ? nullptr : untracked.bagUntracked;
                finalKey = ItemTracker::EnsureUniqueId(player, misc, targetExtra);
                if (!finalKey.IsValid()) {
                    res.message = "허리띠 고유 ID 부여에 실패했습니다.";
                    return;
                }
            }

            // 일반 벨트에 아직 PoE 레코드가 없으면 고정 임플리싯을 1회 부여
            if (!ItemTracker::FindByKey(finalKey).has_value()) {
                if (const auto* beltDef = g_itemData->FindBeltByLocalFormId(localId)) {
                    const auto st = SaveLoad::GetStateCopy();
                    Core::PoEItemRecord rec;
                    rec.baseFormId = baseFormId;
                    rec.rarity = Core::ItemRarity::Normal;
                    rec.itemLevel = std::clamp<std::uint32_t>(st.exileLevel, 1, Core::kMaxExileLevel);
                    rec.slotGroup = Core::TokenSlotGroup::Belt;
                    {
                        std::scoped_lock lk(g_rngMutex);
                        rec.implicitAffixes = Core::ItemCrafting::RollBeltImplicits(*beltDef, *g_itemData, g_rng);
                    }
                    ItemTracker::Upsert(finalKey, rec, false);
                }
            }

            SaveLoad::UpdateState([&](PersistentState& st) {
                st.virtualBeltKey = finalKey;
                st.virtualBeltBaseFormId = baseFormId;
            });
            res.ok = true;
            res.resultBaseFormId = baseFormId;
            res.resultKey = finalKey;
            res.message = std::string(misc->GetName() ? misc->GetName() : "허리띠") + "을(를) 장착했습니다.";
        });

        if (res.ok) {
            EquipmentSync::RefreshFromPlayerNow();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::UnequipVirtualBelt()
    {
        CraftActionResult res;
        SaveLoad::RunSerializedTransaction([&]() {
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.virtualBeltKey = {};
                st.virtualBeltBaseFormId = 0;
            });
            res.ok = true;
            res.message = "허리띠 장착을 해제했습니다.";
        });
        EquipmentSync::RefreshFromPlayerNow();
        return res;
    }

    CraftActionResult CraftingRuntime::EquipCharm(std::uint8_t slotIndex, Core::CharmKind kind)
    {
        CraftActionResult res;
        if (!Core::ActiveContentFeatures().charms) {
            res.message = "참 장착은 아직 열리지 않았습니다.";
            return res;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_charmSystem || slotIndex >= Core::kMaxCharmSlots) {
            res.message = "참 슬롯을 사용할 수 없습니다.";
            return res;
        }
        const auto localId = FormIds::CharmLocalFormId(kind);
        auto* charmMisc = localId ? FormIds::Lookup<RE::TESObjectMISC>(localId) : nullptr;
        if (!charmMisc) {
            res.message = "해당 참 폼을 찾지 못했습니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            const std::uint8_t unlocked = g_charmSystem->UnlockedSlots();
            if (slotIndex >= unlocked) {
                res.message = "허리띠 등급이 낮아 해당 참 칸이 잠겨 있습니다.";
                return;
            }
            if (CountBoundObjectInInventory(player, charmMisc) < 1) {
                res.message = "가방에 선택한 참이 없습니다.";
                return;
            }

            // 검수 M6: 단일 슬롯 원자 갱신(SetSlot)으로 다른 칸의 전투 스레드 충전 차감 덮어쓰기(TOCTOU) 방지
            const auto curSlot = g_charmSystem->Slots()[slotIndex];
            if (curSlot.occupied) {
                if (auto* oldMisc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CharmLocalFormId(curSlot.kind))) {
                    player->AddObjectToContainer(oldMisc, nullptr, 1, nullptr);
                }
            }
            player->RemoveItem(charmMisc, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);

            Core::CharmSlotState nextSlot{};
            nextSlot.occupied = true;
            nextSlot.kind = kind;
            // U4 확정(2026-11-20): 탈착/재장착 무한 충전 악용 차단을 위해 신규 장착 시 항상 0 충전으로 시작(처치로만 충전)
            nextSlot.charges = 0.0;
            g_charmSystem->SetSlot(slotIndex, nextSlot);
            SaveLoad::PersistCharmSlotsFromSystem();

            res.ok = true;
            res.resultBaseFormId = charmMisc->GetFormID();
            res.message = std::string(charmMisc->GetName() ? charmMisc->GetName() : "참") + "을(를) 장착했습니다.";
        });
        return res;
    }

    CraftActionResult CraftingRuntime::UnequipCharm(std::uint8_t slotIndex)
    {
        CraftActionResult res;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !g_charmSystem || slotIndex >= Core::kMaxCharmSlots) {
            res.message = "잘못된 참 슬롯입니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            const auto curSlot = g_charmSystem->Slots()[slotIndex];
            if (!curSlot.occupied) {
                res.message = "비어 있는 참 슬롯입니다.";
                return;
            }
            if (auto* oldMisc = FormIds::Lookup<RE::TESObjectMISC>(FormIds::CharmLocalFormId(curSlot.kind))) {
                player->AddObjectToContainer(oldMisc, nullptr, 1, nullptr);
            }
            g_charmSystem->SetSlot(slotIndex, Core::CharmSlotState{});
            SaveLoad::PersistCharmSlotsFromSystem();
            res.ok = true;
            res.message = "참을 가방으로 회수했습니다.";
        });
        return res;
    }

    CraftActionResult CraftingRuntime::EquipGen1Charm(std::uint8_t slotIndex, std::string_view charmId)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* system = Gen1CharmRuntime::System();
        if (!Core::ActiveContentFeatures().charms || !player || !system || slotIndex >= Core::kMaxGen1CharmSlots) {
            return { false, "호신부 칸을 사용할 수 없습니다." };
        }
        const auto* charm = g_gen1ItemPack ? g_gen1ItemPack->FindCharm(charmId) : nullptr;
        auto* form = charm ? LookupGen1CharmMisc(charm->id) : nullptr;
        if (!form) {
            return { false, "해당 호신부를 찾지 못했습니다." };
        }
        CraftActionResult result;
        SaveLoad::RunSerializedTransaction([&]() {
            const auto slot = system->SlotViews()[slotIndex];
            if (!slot.unlocked) {
                result.message = "허리띠가 열어 준 호신부 칸만 사용할 수 있습니다.";
                return;
            }
            if (CountBoundObjectInInventory(player, form) < 1) {
                result.message = "가방에 선택한 호신부가 없습니다.";
                return;
            }
            auto* previousForm = slot.charmId.empty() ? nullptr : LookupGen1CharmMisc(slot.charmId);
            if (!slot.charmId.empty() && !previousForm) {
                result.message = "장착 중인 호신부의 게임 폼을 찾지 못했습니다.";
                return;
            }
            if (!ChangeGen1CharmCount(player, form, -1)) {
                result.message = "가방에서 호신부를 꺼내지 못했습니다.";
                return;
            }
            const bool returnedPrevious = previousForm && ChangeGen1CharmCount(player, previousForm, 1);
            if ((previousForm && !returnedPrevious) || !system->EquipCharm(slotIndex, charm->id)) {
                const bool removedPrevious = !returnedPrevious || ChangeGen1CharmCount(player, previousForm, -1);
                const bool refunded = ChangeGen1CharmCount(player, form, 1);
                if (!removedPrevious || !refunded) {
                    SKSE::log::error("CraftingRuntime: charm equip rollback incomplete (previous {}, new {}).",
                        removedPrevious, refunded);
                }
                result.message = "호신부를 장착하지 못했습니다.";
                return;
            }
            PublishGen1CharmSlots();
            result.ok = true;
            result.resultBaseFormId = form->GetFormID();
            result.message = charm->nameKo.value_or(charm->nameEn) + "을(를) 장착했습니다.";
        });
        return result;
    }

    CraftActionResult CraftingRuntime::UnequipGen1Charm(std::uint8_t slotIndex)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* system = Gen1CharmRuntime::System();
        if (!player || !system || slotIndex >= Core::kMaxGen1CharmSlots) {
            return { false, "잘못된 호신부 칸입니다." };
        }
        CraftActionResult result;
        SaveLoad::RunSerializedTransaction([&]() {
            const auto slot = system->SlotViews()[slotIndex];
            if (slot.charmId.empty()) {
                result.message = "비어 있는 호신부 칸입니다.";
                return;
            }
            auto* form = LookupGen1CharmMisc(slot.charmId);
            if (!form || !ChangeGen1CharmCount(player, form, 1)) {
                result.message = "호신부를 가방으로 회수하지 못했습니다.";
                return;
            }
            if (!system->UnequipCharm(slotIndex)) {
                if (!ChangeGen1CharmCount(player, form, -1)) {
                    SKSE::log::error("CraftingRuntime: charm unequip rollback incomplete.");
                }
                result.message = "호신부 회수를 완료하지 못했습니다.";
                return;
            }
            PublishGen1CharmSlots();
            result.ok = true;
            result.message = "호신부를 가방으로 회수했습니다.";
        });
        return result;
    }

    bool CraftingRuntime::ReturnGen1CharmToInventory(RE::PlayerCharacter* player, std::string_view charmId)
    {
        auto* form = LookupGen1CharmMisc(charmId);
        return player && form && ChangeGen1CharmCount(player, form, 1);
    }

    void CraftingRuntime::SyncGen1CharmSlots(RE::PlayerCharacter* player, std::uint8_t unlockedSlots)
    {
        if (auto* system = Gen1CharmRuntime::System()) {
            SaveLoad::RunSerializedTransaction([&]() {
                system->SetUnlockedSlots(unlockedSlots);
                const auto effectiveSlots = system->UnlockedSlots();
                for (const auto& slot : system->Slots()) {
                    if (slot.slotIndex < effectiveSlots) {
                        continue;
                    }
                    if (ReturnGen1CharmToInventory(player, slot.charmId)) {
                        system->UnequipCharm(slot.slotIndex);
                    } else {
                        SKSE::log::warn("CraftingRuntime: could not return {} from locked charm slot {}; kept equipped.",
                            slot.charmId, slot.slotIndex);
                    }
                }
                PublishGen1CharmSlots();
            });
        }
    }

    CraftActionResult CraftingRuntime::SocketPassiveJewel(
        std::uint32_t nodeId,
        RE::FormID baseFormId,
        std::uint16_t uniqueId)
    {
        // 장착 게이트와 무관하게 이미 박힌 주얼은 회수할 수 있다.
        if (!Core::ActiveContentFeatures().jewelSocketing) {
            g_jewelSocketGateRejections.fetch_add(1, std::memory_order_relaxed);
            return { false, "이 팩에서는 장착된 주얼의 회수만 할 수 있습니다." };
        }
        CraftActionResult res;
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* jewelMisc = RE::TESForm::LookupByID<RE::TESObjectMISC>(baseFormId);
        const auto localId = jewelMisc ? FormIds::ResolveLocalFormIdIfOurs(jewelMisc->GetFormID()) : 0;
        if (g_gen1ItemPack) {
            const auto base = Core::Gen1JewelBaseIdFromLocalFormId(localId);
            if (!player || !base || !g_treeData || !g_treeData->IsLoaded()) {
                return { false, JewelText::missingTree };
            }
            if (!SaveLoad::RunSerializedTransaction([&] {
                auto working = SaveLoad::GetStateCopy();
                if (!Core::PassiveTree::IsAllocatedJewelSocket(*g_treeData, working.tree, nodeId)) {
                    res.message = JewelText::allocateFirst;
                    return;
                }
                const Core::InventoryItemKey key{ player->GetFormID(), uniqueId };
                const auto item = ItemTracker::FindGen1ByKey(key, baseFormId);
                auto* extra = ItemTracker::FindExtraListByKey(player, jewelMisc, key);
                if (!item || item->baseId != *base || item->itemClass != Core::Gen1ItemClass::Jewel ||
                    !extra || extra->GetCount() != 1 || !Core::ValidateGen1ItemAgainstPack(*g_gen1ItemPack, *item)) {
                    res.message = JewelText::missingInstance;
                    return;
                }
                if (Core::PassiveTree::IsPhylactery(working.tree.generation, nodeId) &&
                    item->rarity == Core::Gen1Rarity::Unique) {
                    res.message = JewelText::phylactery;
                    return;
                }
                auto& jewels = working.gen1SocketedJewels;
                const auto old = std::ranges::find(jewels, nodeId, &Core::Gen1GearRecord::SocketedJewel::nodeId);
                if (old == jewels.end() && jewels.size() >= Core::SaveRecord::kMaxSocketedJewels) {
                    res.message = JewelText::full;
                    return;
                }
                auto equippedSockets = jewels;
                const auto oldIndex = old - jewels.begin();
                if (old != jewels.end()) {
                    if (!Core::ValidateGen1ItemAgainstPack(*g_gen1ItemPack, old->item)) {
                        res.message = kIncompatibleJewel;
                        return;
                    }
                    equippedSockets[oldIndex].item = *item;
                } else {
                    equippedSockets.push_back({ nodeId, *item });
                }
                CraftActionResult success{ true, JewelText::equipped, baseFormId };
                success.resultGen1Record = item;
                CraftActionResult failed{ false, JewelText::removeFailed };
                CraftActionResult uncertain{ false, JewelText::uncertainRemoval };
                CraftActionResult oldReturned{ false, "새 주얼 장착에 실패했습니다. 기존 주얼은 가방으로 돌아왔습니다." };
                JewelGrantResult previous;
                if (old != jewels.end()) {
                    previous = GiveGen1Jewel(player, old->item);
                    success.returnedJewelKey = oldReturned.returnedJewelKey = previous.action.resultKey;
                    if (previous.delivery != Core::JewelDelivery::Tracked) {
                        if (previous.delivery == Core::JewelDelivery::Untracked) {
                            jewels.erase(old);
                            SaveLoad::SetGen1SocketedJewels(jewels);
                        }
                        res = std::move(previous.action);
                        return;
                    }
                }
                const auto removed = RemoveBagJewel(player, jewelMisc, key);
                if (removed != Core::JewelRemoval::Removed) {
                    bool ambiguous = removed == Core::JewelRemoval::Uncertain;
                    if (previous.delivery == Core::JewelDelivery::Tracked) {
                        const auto& returned = previous.action;
                        auto* form = RE::TESForm::LookupByID<RE::TESBoundObject>(returned.resultBaseFormId);
                        const auto rollback = RemoveBagJewel(player, form, returned.resultKey);
                        if (rollback == Core::JewelRemoval::InBag) {
                            jewels.erase(old);
                            SaveLoad::SetGen1SocketedJewels(jewels);
                            res = std::move(oldReturned);
                            return;
                        }
                        if (rollback == Core::JewelRemoval::Uncertain) ambiguous = true;
                    }
                    res = ambiguous ? std::move(uncertain) : std::move(failed);
                    return;
                }
                SaveLoad::SetGen1SocketedJewels(equippedSockets);
                res = std::move(success);
            }, true)) res.message = SaveLoad::kGearPending;
            SaveLoad::SyncStateToStatEngine();
            return res;
        }
        const auto colorOpt = FormIds::JewelColorFromLocalFormId(localId);
        if (!player || !jewelMisc || !colorOpt.has_value() || !g_treeData || !g_treeData->IsLoaded()) {
            res.message = "유효한 패시브 주얼 또는 트리 데이터가 아닙니다.";
            return res;
        }
        SaveLoad::RunSerializedTransaction([&]() {
            PersistentState working = SaveLoad::GetStateCopy();
            if (!Core::PassiveTree::IsAllocatedJewelSocket(*g_treeData, working.tree, nodeId)) {
                res.message = JewelText::allocateFirst;
                return;
            }

            const RE::FormID playerId = player->GetFormID();
            Core::PoEItemRecord jewelRec;
            RE::ExtraDataList* removeExtra = nullptr;
            Core::InventoryItemKey trackedKey{};

            if (uniqueId != 0) {
                trackedKey = Core::InventoryItemKey{ playerId, uniqueId };
                removeExtra = ItemTracker::FindExtraListByKey(player, jewelMisc, trackedKey);
                if (!removeExtra) {
                    res.message = JewelText::missingInstance;
                    return;
                }
                if (const auto found = ItemTracker::FindByKey(trackedKey)) {
                    jewelRec = *found;
                } else {
                    jewelRec.baseFormId = baseFormId;
                    jewelRec.rarity = Core::ItemRarity::Normal;
                    jewelRec.itemLevel = std::clamp<std::uint32_t>(working.exileLevel, 1, Core::kMaxExileLevel);
                    jewelRec.slotGroup = Core::TokenSlotGroup::Jewel;
                    jewelRec.jewelColor = *colorOpt;
                }
            } else {
                const auto untracked = InspectUntrackedItems(player, jewelMisc);
                if (untracked.untrackedTotal < 1) {
                    res.message = "가방에 일반 주얼이 없습니다.";
                    return;
                }
                removeExtra = untracked.hasPlainStack ? nullptr : untracked.bagUntracked;
                jewelRec.baseFormId = baseFormId;
                jewelRec.rarity = Core::ItemRarity::Normal;
                jewelRec.itemLevel = std::clamp<std::uint32_t>(working.exileLevel, 1, Core::kMaxExileLevel);
                jewelRec.slotGroup = Core::TokenSlotGroup::Jewel;
                jewelRec.jewelColor = *colorOpt;
            }

            if (Core::PassiveTree::IsPhylactery(g_treeData->Generation(), nodeId) &&
                (jewelRec.slotGroup != Core::TokenSlotGroup::Jewel || jewelRec.rarity == Core::ItemRarity::Unique)) {
                res.message = JewelText::phylactery;
                return;
            }

            // 검수 C4: 기존 소켓 주얼이 있으면 반환 성공을 먼저 확인한 뒤에만 교체(실패 시 롤백해 영구 소실 차단)
            bool returnedOld = false;
            if (auto oldIt = working.socketedJewels.find(nodeId); oldIt != working.socketedJewels.end()) {
                if (!TryReturnJewelToInventory(player, oldIt->second)) {
                    res.message = "기존 주얼을 가방으로 반환하는 데 실패해 교체를 취소했습니다.";
                    return;
                }
                returnedOld = true;
            }

            // 가방에서 1개 차감 후 트리 소켓에 직접 소유 저장(Q-6: 일반 주얼은 RemovePlainItem으로 추적 주얼 보호)
            if (removeExtra) {
                player->RemoveItem(jewelMisc, 1, RE::ITEM_REMOVE_REASON::kRemove, removeExtra, nullptr);
            } else {
                if (!UniqueIdUtil::RemovePlainItem(player, jewelMisc, 1)) {
                    if (returnedOld) {
                        working.socketedJewels.erase(nodeId);
                        SaveLoad::UpdateState([&](PersistentState& st) {
                            st.socketedJewels = working.socketedJewels;
                        });
                    }
                    res.message = "가방에서 일반 주얼을 안전하게 차감하지 못했습니다.";
                    return;
                }
            }
            if (trackedKey.IsValid()) {
                ItemTracker::RemoveByKey(trackedKey);
            }

            working.socketedJewels[nodeId] = jewelRec;
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.socketedJewels = working.socketedJewels;
            });
            res.ok = true;
            res.resultBaseFormId = baseFormId;
            res.resultRecord = jewelRec;
            res.message = JewelText::equipped;
        });

        if (res.ok) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::UnsocketPassiveJewel(std::uint32_t nodeId)
    {
        CraftActionResult res;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            res.message = "플레이어를 찾지 못했습니다.";
            return res;
        }

        if (!SaveLoad::RunSerializedTransaction([&]() {
            PersistentState working = SaveLoad::GetStateCopy();
            if (g_gen1ItemPack) {
                auto& jewels = working.gen1SocketedJewels;
                auto it = std::ranges::find(jewels, nodeId, &Core::Gen1GearRecord::SocketedJewel::nodeId);
                if (it != jewels.end()) {
                    if (!Core::ValidateGen1ItemAgainstPack(*g_gen1ItemPack, it->item)) {
                        res.message = kIncompatibleJewel;
                        return;
                    }
                    auto grant = GiveGen1Jewel(player, it->item);
                    if (grant.delivery != Core::JewelDelivery::Unchanged) {
                        jewels.erase(it);
                        SaveLoad::SetGen1SocketedJewels(jewels);
                    }
                    res = std::move(grant.action);
                    return;
                }
            }
            auto it = working.socketedJewels.find(nodeId);
            if (it == working.socketedJewels.end()) {
                res.message = "해당 소켓에 장착된 주얼이 없습니다.";
                return;
            }
            const auto rec = it->second;
            Core::InventoryItemKey newKey{};
            RE::FormID returnedBaseId = 0;
            if (!TryReturnJewelToInventory(player, rec, &newKey, &returnedBaseId)) {
                res.message = "주얼 가방 반환 추적에 실패했습니다.";
                return;
            }
            working.socketedJewels.erase(it);
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.socketedJewels = working.socketedJewels;
            });

            res.ok = true;
            res.resultBaseFormId = returnedBaseId;
            res.resultKey = newKey;
            res.resultRecord = rec;
            // 재검수 R-15: 실물은 돌아왔지만 추적에 실패해 어픽스를 묶지 못한 경우를 그대로 알린다.
            res.message = newKey.IsValid()
                ? JewelText::returned
                : "패시브 주얼을 가방으로 회수했지만 추적에 실패해 어픽스가 사라졌습니다.";
        }, g_gen1ItemPack != nullptr)) res.message = SaveLoad::kGearPending;

        if (res.ok || g_gen1ItemPack) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    CraftActionResult CraftingRuntime::ToggleAuraSlot(std::uint8_t slotIndex)
    {
        CraftActionResult res;
        if (slotIndex >= Core::kSkillSlotCount || !g_dataPack || !g_dataPack->IsLoaded() || !g_config || !g_statEngine) {
            res.message = "잘못된 스킬 슬롯입니다.";
            return res;
        }

        SaveLoad::RunSerializedTransaction([&]() {
            PersistentState working = SaveLoad::GetStateCopy();
            const auto& slot = working.slots[slotIndex];
            if (!slot.occupied) {
                res.message = "해당 슬롯에 장착된 젬이 없습니다.";
                return;
            }
            const auto gemGeneration = SaveLoad::WorldGemGeneration();
            if (!Core::GemForms::AllowsExecution(gemGeneration, slot.gem.gemId)) {
                res.message = std::string(Core::GemForms::UseReasonText(
                    Core::GemForms::ClassifyUse(gemGeneration, slot.gem.gemId).reason));
                return;
            }
            const auto* def = g_dataPack->FindGem(slot.gem.gemId, gemGeneration);
            if (!def) {
                res.message = "정신력 예약 스킬을 찾지 못했습니다.";
                return;
            }

            const std::uint16_t bit = static_cast<std::uint16_t>(1u << slotIndex);
            const bool turningOn = (working.activeAuraMask & bit) == 0;
            const auto proposedMask = static_cast<std::uint16_t>(working.activeAuraMask ^ bit);
            if (turningOn) {
                // 저장 상태와 현재 장비를 합친 뒤 스냅숏과 같은 입력으로 미리 계산한다.
                SaveLoad::SyncStateToStatEngine();
                const auto preview = g_statEngine->PreviewSpiritToggle(slotIndex, proposedMask, *g_dataPack, *g_config);
                if (!preview.canReserve) {
                    res.message = "정신력 예약이 가능한 스킬에만 사용할 수 있습니다.";
                    return;
                }
                if (g_config->enforceGemRequirements && !preview.meetsRequirements) {
                    res.message = def->name + " 요구치(레벨/능력치)를 충족하지 못했습니다.";
                    return;
                }
                if (preview.missingLinkedSkill) {
                    res.message = def->id == "gem.Blasphemy" ? "요구치를 충족한 저주 스킬 젬을 하나 끼우세요." :
                        "요구치를 충족한 원거리 공격 젬을 하나 끼우세요.";
                    return;
                }
                if (preview.weaponBlocked) {
                    res.message = def->name + "은(는) 무기를 들어야 켤 수 있습니다.";
                    return;
                }
                if (!preview.RequestFitsSpirit()) {
                    res.message = std::format("정신력이 부족합니다 (예약 필요 {} / 최대 {}).", preview.requestedSpirit, preview.maxSpirit);
                    return;
                }
                res.message = std::format("{} 활성화 (정신력 예약 {}/{}).", def->name, preview.reservedSpirit, preview.maxSpirit);
            } else {
                res.message = def->name + " 비활성화.";
            }

            SaveLoad::UpdateState([&](PersistentState& st) {
                st.activeAuraMask = proposedMask;
            });
            res.ok = true;
        });

        if (res.ok) {
            SaveLoad::SyncStateToStatEngine();
        }
        return res;
    }

    CraftingRuntime::GateStats CraftingRuntime::GetGateStatsForTest() noexcept
    {
        return { g_jewelSocketGateRejections.load(std::memory_order_relaxed) };
    }
}
