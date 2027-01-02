#include "PCH.h"
#include "runtime/UniqueIdUtil.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "core/BowSupports.h"
#include "core/StarterChoice.h"
#include "runtime/CombatHooks.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/DaggerSkillRuntime.h"
#include "core/DaggerSkills.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/UiBridge.h"
#include "runtime/AutoTest.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BloodLossRuntime.h"
#include "runtime/InfusionRuntime.h"
#include "runtime/RunicWardRuntime.h"
#include "runtime/BreachRuntime.h"
#include "core/ChayulaFlames.h"
#include "core/RunicWard.h"
#include "runtime/SandDiskRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/BladePillarRuntime.h"
#include "core/BladePillar.h"
#include "core/BloodLoss.h"
#include "core/SandDisk.h"
#include "runtime/BuffRuntime.h"
#include "runtime/CraftingRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FormIds.h"
#include "runtime/GemInventory.h"
#include "runtime/GearPictures.h"
#include "runtime/GridProvider.h"
#include "core/ItemTooltipLines.h"
#include "runtime/Gen1CharmRuntime.h"
#include "runtime/ItemTracker.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModState.h"
#include "runtime/MapPackRuntime.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/ProxySpellRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "core/SwordSkills.h"
#include "runtime/SkillExecution.h"
#include "runtime/TotemRuntime.h"
#include "runtime/TrueHudBridge.h"
#include "runtime/UiHost.h"
#include "runtime/SkyUiTooltip.h"
#include "runtime/UncutGemRuntime.h"
#include "runtime/SettingsMenu.h"
#include "runtime/UserSettingsStore.h"
#include "core/ComboKey.h"
#include "runtime/SkillCombo.h"

#include "core/GemHelp.h"
#include "core/InputAssignment.h"
#include "core/ContentFeatures.h"
#include "core/Gen1DropForms.h"
#include "core/EnemyEsHud.h"
#include "core/GemTransaction.h"
#include "core/ItemCrafting.h"
#include "core/ItemFormatter.h"
#include "core/KillTracker.h"
#include "core/MapSystem.h"
#include "core/MetaBuffCore.h"
#include "core/NativeBinding.h"
#include "core/PassiveTree.h"
#include "core/Config.h"
#include "core/DamageConversion.h"
#include "core/RulesPack.h"
#include "core/UiBuildCheck.h"
#include "core/UncutGems.h"

#include <algorithm>
#include <bitset>
#include <chrono>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        using json = nlohmann::json;
        using Clock = std::chrono::steady_clock;
        namespace UiBuildCheck = Core::UiBuildCheck;


        // 지도 팩 목록 파일의 던전 유형 키(tools/dungeon-clone/dungeons.json의 type)를 화면 문구로 바꾼다.
        // 모르는 유형은 키를 그대로 보인다.
        [[nodiscard]] std::string MapDungeonTypeLabel(std::string_view type)
        {
            static constexpr std::pair<std::string_view, std::string_view> kLabels[] = {
                { "mine", "광산" },
                { "cave", "동굴" },
                { "nordic_barrow", "노르드 고분" },
                { "dwemer_ruin", "드웨머 유적" },
                { "grove", "숲" },
            };
            for (const auto& [key, label] : kLabels) {
                if (key == type) {
                    return std::string(label);
                }
            }
            return std::string(type);
        }
        constexpr auto kKoLangPath = "Data/SKSE/Plugins/SkyrimPoE/lang/ko-KR.json";
        constexpr auto kEnLangPath = "Data/SKSE/Plugins/SkyrimPoE/lang/en-US.json";
        constexpr auto kJsUpdateHud = "poeUpdateHud";
        constexpr auto kJsUpdateEnemyEs = "poeUpdateEnemyEs";
        constexpr auto kJsSetHudLayout = "poeSetHudLayout";
        constexpr auto kJsUpdatePanel = "poeUpdatePanel";
        constexpr auto kJsOnPanelOpen = "poeOnPanelOpen";
        constexpr auto kJsOnPanelClose = "poeOnPanelClose";
        constexpr auto kJsToast = "poeToast";
        constexpr auto kJsUpdateSkillRuntime = "poeUpdateSkillRuntime";
        constexpr auto kJsUpdateGearPictures = "poeUpdateGearPictures";
        constexpr auto kViewRetryCooldown = std::chrono::seconds(5);
        constexpr std::uint8_t kTabSkills = 0;
        constexpr std::uint8_t kTabTree = 1;
        constexpr std::uint8_t kTabGear = 2;
        constexpr std::uint8_t kTabMaps = 3;

        std::string_view TabNameFromId(std::uint8_t tab) noexcept
        {
            switch (tab) {
                case kTabTree: return "tree";
                case kTabGear: return "gear";
                case kTabMaps: return "maps";
                default:       return "skills";
            }
        }

        std::uint8_t TabIdFromName(std::string_view name) noexcept
        {
            if (name == "tree") return kTabTree;
            if (name == "gear") return kTabGear;
            if (name == "maps") return kTabMaps;
            return kTabSkills;
        }

        const char* EquipSlotLabelKo(Core::EquipSlot slot) noexcept
        {
            switch (slot) {
                case Core::EquipSlot::MainHand: return "주무기";
                case Core::EquipSlot::OffHand:  return "보조장비";
                case Core::EquipSlot::Helmet:   return "투구";
                case Core::EquipSlot::Body:     return "갑옷";
                case Core::EquipSlot::Gloves:   return "장갑";
                case Core::EquipSlot::Boots:    return "신발";
                case Core::EquipSlot::Amulet:   return "목걸이";
                case Core::EquipSlot::Ring1:    return "반지 1";
                case Core::EquipSlot::Ring2:    return "반지 2";
                case Core::EquipSlot::Belt:     return "허리띠";
                default:                        return "장비";
            }
        }

        using Core::TokenSlotGroupLabelKo;

        const char* RarityStr(Core::ItemRarity r) noexcept
        {
            switch (r) {
                case Core::ItemRarity::Magic:  return "magic";
                case Core::ItemRarity::Rare:   return "rare";
                case Core::ItemRarity::Unique: return "unique";
                default:                       return "normal";
            }
        }

        Core::CommandQueue* g_queue = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        Core::EnergyShieldPool* g_esPool = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::PassiveTreeData* g_treeData = nullptr;
        const Core::ItemData* g_itemData = nullptr;
        const Core::Gen1ItemPack* g_gen1Items = nullptr;
        const Core::Config* g_config = nullptr;
        Core::SkillSystem* g_skillSystem = nullptr;
        Core::CharmSystem* g_charmSystem = nullptr;
        bool g_installed = false;

        // 결정 311: 패널 뷰와 HUD 뷰는 따로 불러온다.
        std::atomic_bool g_panelDomReady{ false };
        std::atomic_bool g_hudDomReady{ false };
        // Magelight 이벤트(게임 메인 스레드가 아닐 수 있음)는 플래그만 세우고 Tick에서 처리한다(결정 311).
        std::atomic_bool g_hostUiModeExited{ false };
        std::atomic_bool g_hostUiModeRefused{ false };
        std::atomic_bool g_panelReloaded{ false };
        std::atomic_bool g_hudReloaded{ false };
        Clock::time_point g_lastCreateAttempt{};
        bool g_hasTriedCreate = false;

        // 주 갱신/메인 스레드에서만 읽고 쓰는 패널·포커스·탭 상태
        std::atomic_bool g_panelOpen{ false };
        std::atomic<std::uint8_t> g_activeTab{ kTabSkills };
        std::atomic_bool g_searchFocused{ false };
        bool g_acquiredFocus = false;
        std::atomic_bool g_hudShown{ false };
        bool g_panelViewShown = false;  // 패널 뷰를 보이게 했는가(열린 동안, 또는 첫 불러오기를 앞당길 때)
        bool g_inputHooked = false;
        std::bitset<256> g_hiddenKeys;
        std::atomic_bool g_needCloseOnMain{ false };
        std::atomic_bool g_needResetOnMain{ false };
        std::atomic<std::uint64_t> g_lastProcessedReqId{ 0 };
        bool g_uiBuildMismatch = false;
        std::atomic<std::uint64_t> g_gearGateRejections{ 0 };
        std::atomic<std::uint64_t> g_gearGatePasses{ 0 };
        // 받은 buildId, 받은 uiProtocol, 기대 buildId. 기대 프로토콜은 실행 중 고정이다.
        std::set<std::tuple<std::string, std::string, std::string>> g_loggedUiBuildMismatches;
        constexpr std::size_t kMaxLoggedUiBuildMismatches = 32;
        bool g_uiBuildMismatchOverflowLogged = false;

        // 직전 HUD 스냅샷(값이 실제로 바뀔 때만 JS로 푸시해 유휴 프레임 비용 0 유지)
        struct CachedHud
        {
            bool valid = false;
            Core::BowShotReport bow;
            int esCurrent = -1;
            int esMax = -1;
            std::uint32_t exileLevel = 0;
            std::uint64_t exileXp = 0;
            std::uint64_t exileReqXp = 0;
            std::int32_t unallocatedPts = -1;
            std::uint32_t spiritReserved = 0;
            std::uint32_t spiritMax = 0;
            int guardShield = 0;
            int guardMax = 0;
            std::size_t hhStacks = 0;
            Core::PerCharge<std::uint8_t> charges{};
            Core::PerInfusion<std::uint8_t> infusions{};
            std::uint8_t charmUnlocked = 0;
            std::uint8_t charmActiveMask = 0;
            std::array<int, Core::kMaxCharmSlots> charmCharges{ -1, -1, -1 };
            std::array<int, Core::kMaxCharmSlots> charmKinds{ -1, -1, -1 };
            std::vector<Core::Gen1CharmSystem::ActiveEffect> charmEffects;
            bool mapActive = false;
            bool mapIsArena4 = false;
            bool mapInCell = false;
            bool mapBossKilled = false;
            bool mapFailed = false;
            bool mapExternalDeath = false;
            bool mapArena4Unlocked = false;
            std::uint8_t mapTier = 0;
            std::uint8_t mapPortalsRem = 0;
            std::uint8_t mapArenaPhase = 1;
            std::uint32_t mapAreaLevel = 0;
        };
        CachedHud g_lastHud;

        // 결정 185: 직전에 보낸 적 ES 표시 값과 이름(바뀔 때만 JS로 보냄)
        struct CachedEnemyEs
        {
            bool valid = false;
            Core::EnemyEsView view{};
            std::string name;
            bool fighting = false;
        };
        CachedEnemyEs g_lastEnemyEs;

        // HUD 뷰가 지금 그리는 배치(결정 556). 설정이 바뀌면 다른 스냅숏이 되므로 다시 보낸다.
        UserSettingsStore::Snapshot g_sentHudSettings;
        // 세이브를 불러올 때마다 바뀐다. HUD가 불러오기로 바뀐 레벨·경험치를 얻은 것으로 보지 않게 한다.
        std::uint32_t g_hudSession = 0;

        json PanelKeyLabels()
        {
            const auto settings = UserSettingsStore::Get();
            json labels = json::object();
            for (std::size_t i = 0; i < Core::kPanelActionCount; ++i) {
                labels[std::string(Core::PanelActions()[i].id)] = UserSettingsStore::KeyLabel(settings->keys[i]);
            }
            return labels;
        }

        json HudLayoutPayload()
        {
            json layout = Core::HudLayoutJson(*UserSettingsStore::Get());
            layout["keyLabels"] = PanelKeyLabels();
            return layout;
        }

        // 표시 후보로 쓸 수 있는 액터인지 보고, 적인지와 몬스터 프로필의 최대 ES를 붙인다(주 갱신 스레드).
        Core::EnemyEsCandidate MakeEnemyEsCandidate(RE::Actor* actor, RE::PlayerCharacter* player)
        {
            Core::EnemyEsCandidate candidate;
            if (!actor || !player || actor == player || actor->IsDead() || actor->IsDisabled() || actor->IsDeleted() ||
                !actor->Is3DLoaded()) {
                return candidate;
            }
            candidate.formId = actor->GetFormID();
            candidate.alive = true;
            // 적: 아군(동료·소환·지배)이 아니고, 처치 보상과 같은 기준으로 적대(지도 몬스터는 교전 전에도 적, 결정 181)
            candidate.enemy = !SkillExecution::IsAllyOfPlayer(player, actor) &&
                SkillExecution::IsHostileForFirstHitReward(actor, player);
            if (const auto profile = MonsterRuntime::GetProfileCopy(candidate.formId)) {
                candidate.maxEs = profile->maxEsSkyrim;
            }
            return candidate;
        }

        // 결정 185: 조준점의 살아 있는 적(ES가 없으면 숨김), 없으면 마지막 교전 적(5초)의 ES를 화면 위 가운데에 보여 준다.
        // 자체 패널이 열려 있거나 TrueHUD 특수 바를 쓰는 동안(결정 186)에는 숨긴다. 값이나 이름이 바뀔 때만 보낸다.
        void PushEnemyEsIfChanged(bool panelOpen)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            RE::NiPointer<RE::Actor> target;
            Core::EnemyEsView view{};
            bool fighting = false;
            if (!panelOpen && player && !TrueHudBridge::OwnsSpecialBar()) {
                RE::NiPointer<RE::Actor> crosshairActor;
                if (const auto* pick = RE::CrosshairPickData::GetSingleton()) {
                    if (const auto ref = pick->GetActiveTarget().get()) {
                        crosshairActor = RE::NiPointer<RE::Actor>(ref->As<RE::Actor>());
                    }
                }
                const auto crosshairCandidate = MakeEnemyEsCandidate(crosshairActor.get(), player);
                // 교전 기록이 아직 유효할 때만 폼을 찾는다(만료 뒤 매 프레임 조회하지 않음).
                const auto engaged = MonsterRuntime::GetLastEngagedEnemy();
                fighting = player->IsInCombat() || (engaged.actorId != 0 && Core::IsEnemyEsEngagementRecent(engaged.ageSec));
                RE::NiPointer<RE::Actor> engagedActor;
                Core::EnemyEsCandidate engagedCandidate;
                if (engaged.actorId != 0 && Core::IsEnemyEsEngagementRecent(engaged.ageSec) &&
                    !Core::IsEnemyEsTargetable(crosshairCandidate)) {
                    engagedActor = RE::NiPointer<RE::Actor>(RE::TESForm::LookupByID<RE::Actor>(engaged.actorId));
                    engagedCandidate = MakeEnemyEsCandidate(engagedActor.get(), player);
                }
                const auto chosen = Core::SelectEnemyEsTarget(crosshairCandidate, engagedCandidate, engaged.ageSec);
                if (chosen != 0) {
                    target = chosen == crosshairCandidate.formId ? crosshairActor : engagedActor;
                    if (const auto profile = MonsterRuntime::GetProfileCopy(chosen)) {
                        view = Core::MakeEnemyEsView(chosen, profile->rarity, profile->currentEsSkyrim, profile->maxEsSkyrim);
                    }
                }
            }
            std::string name;
            if (view.visible && target) {
                const char* displayName = target->GetDisplayFullName();
                name = displayName ? displayName : "";
            }
            fighting = fighting && view.visible;
            if (g_lastEnemyEs.valid && g_lastEnemyEs.view == view && g_lastEnemyEs.name == name &&
                g_lastEnemyEs.fighting == fighting) {
                return;
            }
            g_lastEnemyEs.valid = true;
            g_lastEnemyEs.view = view;
            g_lastEnemyEs.name = name;
            g_lastEnemyEs.fighting = fighting;

            json payload{ { "visible", view.visible } };
            if (view.visible) {
                payload["name"] = name;
                payload["rarity"] = static_cast<int>(view.rarity);
                payload["current"] = view.current;
                payload["max"] = view.max;
                payload["fillPermille"] = view.fillPermille;
                payload["fighting"] = fighting;
            }
            const std::string text = payload.dump(-1, ' ', false, json::error_handler_t::replace);
            UiHost::Call(UiHost::View::Hud, kJsUpdateEnemyEs, text.c_str());
        }
        std::optional<MapTravelStatus> g_panelMapTravel;

        std::string_view MapTravelLabel(Core::MapTravelKind kind)
        {
            using Core::MapTravelKind;
            switch (kind) {
            case MapTravelKind::OpenMap: return "지도 입장";
            case MapTravelKind::OpenArena: return "결투장 입장";
            case MapTravelKind::Reenter: return "지도 재입장";
            case MapTravelKind::Return: return Core::ActiveContentGeneration() == 1 ? "지도 귀환" : "포털 귀환";
            case MapTravelKind::Abandon: return "회차 포기";
            case MapTravelKind::DeathEscape: return "사망 귀환";
            case MapTravelKind::CancelledRun: return "취소 후 귀환";
            case MapTravelKind::SafeEscape: return "안전 탈출";
            }
            return {};
        }

        // 언어 팩 이름 매핑(ko-KR 우선, en-US 폴백)
        std::unordered_map<std::string, std::string> g_gemDisplayNames;
        std::unordered_map<std::string, std::string> g_classDisplayNames;

        void LoadLangNames()
        {
            g_gemDisplayNames.clear();
            g_classDisplayNames.clear();

            auto tryLoad = [](const char* path) -> bool {
                std::ifstream ifs(path, std::ios::binary);
                if (!ifs) {
                    return false;
                }
                try {
                    const auto root = json::parse(ifs);
                    if (root.contains("gems") && root["gems"].is_object()) {
                        for (const auto& [k, v] : root["gems"].items()) {
                            if (v.is_string()) {
                                g_gemDisplayNames[k] = v.get<std::string>();
                            } else if (v.is_object() && v.contains("name") && v["name"].is_string()) {
                                g_gemDisplayNames[k] = v["name"].get<std::string>();
                            }
                        }
                    }
                    if (root.contains("classes") && root["classes"].is_object()) {
                        for (const auto& [k, v] : root["classes"].items()) {
                            if (v.is_string()) {
                                g_classDisplayNames[k] = v.get<std::string>();
                            }
                        }
                    }
                    return true;
                } catch (...) {
                    return false;
                }
            };

            if (!tryLoad(kKoLangPath)) {
                (void)tryLoad(kEnLangPath);
            }
        }

        std::string DisplayGemName(const std::string& gemId)
        {
            if (const auto it = g_gemDisplayNames.find(gemId); it != g_gemDisplayNames.end()) {
                return it->second;
            }
            if (g_dataPack) {
                if (const auto* def = g_dataPack->FindGem(gemId, SaveLoad::WorldGemGeneration())) {
                    return def->name;
                }
            }
            return gemId;
        }

        // 젬 설명(세대 1). 없으면 빈 문자열.
        std::string GemHelp(const std::string& gemId, std::uint8_t level, std::uint8_t quality = 0)
        {
            const auto generation = SaveLoad::WorldGemGeneration();
            const auto* def = g_dataPack && generation >= 1 ? g_dataPack->FindGem(gemId, generation) : nullptr;
            return def ? Core::BuildGemHelpText(*def, std::max<std::uint8_t>(level, 1), quality) : std::string{};
        }

        // 보조 젬의 짧은 효과. 없으면 빈 문자열.
        std::string GemEffect(const std::string& gemId, std::uint8_t level)
        {
            const auto generation = SaveLoad::WorldGemGeneration();
            const auto* def = g_dataPack && generation >= 1 ? g_dataPack->FindGem(gemId, generation) : nullptr;
            return def ? Core::BuildGemEffectText(*def, std::max<std::uint8_t>(level, 1)) : std::string{};
        }

        std::string_view NativeAttackHelpKo(std::string_view bindingId)
        {
            if (bindingId == "attack:Bow") return "활을 놓아 쏘는 화살에 보조 젬을 적용합니다. 매지카 비용이 없습니다. 활에 붙은 옵션은 연결하지 않아도 들어갑니다.";
            return bindingId == "attack:MeleeSlam"
                ? "스카이림 강공격(내려찍기)에 보조 젬을 얹습니다. 원래 모션을 그대로 씁니다. 무기에 붙은 옵션은 연결하지 않아도 들어갑니다."
                : "스카이림 일반 공격(일격)에 보조 젬을 얹습니다. 원래 모션을 그대로 씁니다. 무기에 붙은 옵션은 연결하지 않아도 들어갑니다.";
        }

        std::string DisplayClassName(const std::string& className)
        {
            if (const auto it = g_classDisplayNames.find(className); it != g_classDisplayNames.end()) {
                return it->second;
            }
            return className;
        }

        const char* GemKindStr(Core::GemKind kind) noexcept
        {
            switch (kind) {
                case Core::GemKind::AttackChannel:    return "attack";
                case Core::GemKind::AttackMelee:      return "attack_melee";
                case Core::GemKind::AttackProjectile: return "attack_projectile";
                case Core::GemKind::AttackBow:        return "attack_bow";
                case Core::GemKind::Trigger:          return "trigger";
                case Core::GemKind::Spell:            return "spell";
                case Core::GemKind::Support:          return "support";
                case Core::GemKind::Aura:             return "aura";
                case Core::GemKind::Herald:           return "herald";
                case Core::GemKind::Guard:            return "guard";
                case Core::GemKind::Power:            return "power";
                default:                              return "unknown";
            }
        }

        const char* UncutKindStr(Core::UncutGemKind kind) noexcept
        {
            switch (kind) {
                case Core::UncutGemKind::Skill:   return "skill";
                case Core::UncutGemKind::Support: return "support";
                case Core::UncutGemKind::Spirit:  return "spirit";
            }
            return "unknown";
        }

        bool ViewUsable() noexcept
        {
            return UiHost::ViewUsable();
        }

        bool IsInGameplay()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded() || player->IsDead()) {
                return false;
            }
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return false;
            }
            if (ui->IsMenuOpen(RE::MainMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME) ||
                ui->IsMenuOpen(RE::FaderMenu::MENU_NAME)) {
                return false;
            }
            return true;
        }

        // 결정 120: 제작·캐릭터 생성·대화·책·일시정지 메뉴·텍스트 입력(검색창) 등 다른 UI가 활성이면 패널 열기 및 HUD 노출을 막는다.
        bool IsOtherBlockingMenuOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui) {
                return false;
            }
            // 우리 패널이 UI 모드를 쥐었거나 아직 놓는 중이면, 그 UI 모드가 올린 일시정지 1건·텍스트 입력 1건은 다른 메뉴가
            // 아니다(닫은 직후 다시 열 때 호스트의 해제가 아직 돌지 않은 경우 포함). 그보다 많으면 다른 메뉴가 더 올린 것이다.
            const std::uint32_t ownShare = UiHost::OwnsUiMode() ? 1u : 0u;
            if (ui->numPausesGame > ownShare) {
                return true;
            }
            if (const auto* controls = RE::ControlMap::GetSingleton();
                controls && controls->GetRuntimeData().textEntryCount > static_cast<std::int32_t>(ownShare)) {
                return true;
            }
            // Magelight는 Prisma UI 화면의 포커스를 보지 못한다(두 호스트를 함께 깐 경우). 게임을 멈추지 않는 Prisma 화면 위로 열지 않는다.
            if (ui->IsMenuOpen("PrismaUI_FocusMenu")) {
                return true;
            }
            static constexpr std::array<std::string_view, 22> kBlockingMenus = {
                RE::MainMenu::MENU_NAME,
                RE::LoadingMenu::MENU_NAME,
                RE::Console::MENU_NAME,
                RE::InventoryMenu::MENU_NAME,
                RE::MagicMenu::MENU_NAME,
                RE::MapMenu::MENU_NAME,
                RE::JournalMenu::MENU_NAME,
                RE::DialogueMenu::MENU_NAME,
                RE::ContainerMenu::MENU_NAME,
                RE::BarterMenu::MENU_NAME,
                RE::FavoritesMenu::MENU_NAME,
                RE::TweenMenu::MENU_NAME,
                RE::StatsMenu::MENU_NAME,
                RE::SleepWaitMenu::MENU_NAME,
                RE::CraftingMenu::MENU_NAME,
                RE::RaceSexMenu::MENU_NAME,
                RE::BookMenu::MENU_NAME,
                RE::LockpickingMenu::MENU_NAME,
                RE::GiftMenu::MENU_NAME,
                RE::TrainingMenu::MENU_NAME,
                RE::MessageBoxMenu::MENU_NAME,
                RE::LevelUpMenu::MENU_NAME,
            };
            for (const auto name : kBlockingMenus) {
                if (ui->IsMenuOpen(name)) {
                    return true;
                }
            }
            return false;
        }

        bool IsIgnoredMenuForAutoClose(std::string_view menuName) noexcept
        {
            return menuName.empty() ||
                menuName == RE::HUDMenu::MENU_NAME ||
                menuName == RE::CursorMenu::MENU_NAME ||
                menuName == RE::FaderMenu::MENU_NAME ||
                menuName == RE::MistMenu::MENU_NAME ||
                // SimpleIME는 Magelight가 페이지 글자 칸에 올린 텍스트 입력에 맞춰 자기 메뉴를 띄운다.
                menuName == "SimpleImeMenu" ||
                menuName == GearPictures::kMenuName ||
                UiHost::IsHostMenuName(menuName);
        }

        json SerializeComputedStats(const Core::ComputedSkillStats& cs, const Core::StatSnapshot& snap,
            bool triggered = false)
        {
            const double rate = CycloneRuntime::CurrentRateMultiplier(cs);
            const auto lifeCost = snap.bloodMagic && !snap.poe2Passives && cs.poeLifeCost == 0.0
                ? cs.poeManaCost : cs.poeLifeCost;
            const auto cooldown = cs.kind == Core::GemKind::Guard ? std::max(4.0, cs.cooldownSec)
                : triggered ? std::max(Core::SkillSystem::kMinTriggerCooldownSec, cs.cooldownSec) : cs.cooldownSec;
            json j{
                { "avgDamage", std::round(cs.baseHitDamage.TotalAverage() * 10.0) / 10.0 },
                { "critPct", std::round(cs.EffectiveCritChancePct() * 10.0) / 10.0 },
                { "costPerSecond", cs.CostPerSecond() },
                { "manaPctPerSecond", cs.manaPercentPerMinute / 60.0 },
                { "lifePctPerSecond", cs.lifePercentPerMinute / 60.0 },
                { "manaCost", snap.bloodMagic ? 0.0 : std::round(cs.poeManaCost * rate * 10.0) / 10.0 },
                { "lifeCost", std::round(lifeCost * rate * 10.0) / 10.0 },
                { "areaMult", std::round(cs.areaMult * 100.0) / 100.0 },
                { "cooldownSec", cooldown },
                { "spiritCost", cs.spiritCost },
                { "auraActive", cs.auraActive },
                { "requirementMet", cs.requirementMet },
                { "projectileCount", cs.projectileCount },
                { "chainCount", cs.chainCount },
                { "afterChainDamageMult", cs.afterChainDamageMult },
                { "pierceCount", cs.pierceCount },
                { "forkEnabled", cs.forkEnabled },
                { "spellRepeatCount", cs.spellRepeatCount }
            };
            // 화염구처럼 날아가 맞는 피해와 폭발 피해가 따로인 스킬. avgDamage는 앞의 것이고 범위 피해 보조는 폭발에만 걸린다(결정 557).
            const auto blast = std::ranges::find_if(cs.damageSources, [](const Core::SkillDamageSource& s) {
                return s.isAreaDamage && s.hitDamage.TotalAverage() > 0.0 &&
                    (s.role == Core::DamageSourceRole::OnProjectileImpact || s.role == Core::DamageSourceRole::OnTerrainCollision);
            });
            if (blast != cs.damageSources.end()) {
                j["areaDamage"] = std::round(blast->hitDamage.TotalAverage() * 10.0) / 10.0;
            }
            return j;
        }

        json NativeDescriptorTagsJson(const Core::NativeSpellDescriptor& desc)
        {
            json tags = json::array();
            if (desc.isProjectile) tags.push_back("투사체");
            if (desc.isArea) tags.push_back("범위");
            if (desc.isFire) tags.push_back("화염");
            if (desc.isCold) tags.push_back("냉기");
            if (desc.isLightning) tags.push_back("번개");
            if (desc.isRepeatable) tags.push_back("반복");
            return tags;
        }

        // 메타 젬에 담긴 원본 주문의 스킬 타입을 로드 순서의 주문 폼에서 추론한다(찾지 못하면 적용 대상에서 뺀다).
        Core::NativeSpellTypesLookup NativeMetaChildTypesLookup()
        {
            return [](std::string_view bindingId) -> std::optional<std::unordered_set<std::string>> {
                if (const auto desc = NativeSpellRuntime::DescribeBindingId(bindingId)) {
                    return Core::InferNativeSpellSkillTypes(*desc);
                }
                return std::nullopt;
            };
        }

        // 표시 값 자리 맞춤: 쌓이는 값은 내림(최대에 닿기 전 최대로 보이지 않게), 남은 시간은 올림, 나머지는 반올림.
        // 1e-6: 33.3 × 10 = 332.99…처럼 이진 오차로 상한값이 한 자리 내려가지 않게 한다.
        double FloorTenth(double v) { return std::floor(v * 10.0 + 1e-6) / 10.0; }
        double CeilTenth(double v) { return std::ceil(v * 10.0) / 10.0; }
        double RoundTenth(double v) { return std::round(v * 10.0) / 10.0; }
        double RoundHundredth(double v) { return std::round(v * 100.0) / 100.0; }

        // P4b-3 작업 순서 6: 메타 칸의 에너지·발동·담긴 원본 주문의 유효 여부(MetaRuntime::GetSlotViews).
        // 뷰는 게임이 멈춘 동안(패널이 열린 동안) 그대로다. 젬이나 끼운 것이 그사이 바뀌었으면 pending으로 둔다.
        json BuildMetaRuntimeJson(const Core::SkillSlot& slot, const MetaRuntime::SlotView& view, const Core::ComputedSkillStats* computed)
        {
            if (!view.isMeta || view.gemSignature != Core::MakeMetaEnergySignature(slot.gem)) {
                return json{ { "pending", true } };
            }
            json children = json::array();
            for (const auto& c : view.children) {
                children.push_back(json{
                    { "socketIndex", c.socketIndex },
                    { "bindingId", c.bindingId },
                    { "valid", c.valid },
                    { "reason", c.reason },
                    { "chargeSeconds", RoundHundredth(c.chargeSeconds) },
                    { "damageScale", RoundHundredth(c.damageScale) },
                    { "manaCostMult", RoundHundredth(c.manaCostMult) }
                });
            }
            return json{
                { "pending", false },
                { "active", view.active },
                { "valuesLoaded", view.valuesLoaded },
                { "energy", computed && !computed->auraActive ? 0.0 : FloorTenth(view.energy) },  // 끄면 에너지가 사라진다
                { "maxEnergy", RoundTenth(view.maxEnergy) },
                { "triggers", view.triggers },
                { "skippedForMagicka", view.skippedForMagicka },
                { "children", std::move(children) }
            };
        }

        // P4b-3 작업 순서 6: 버프 칸(BuffRuntime::GetBuffViews). 뷰가 아직 이 칸 젬을 따라오지 않았으면 pending.
        json BuildBuffRuntimeJson(const Core::SkillSlot& slot, const BuffRuntime::SlotView& view)
        {
            if (view.gemId != slot.gem.gemId || view.instanceId != slot.gem.instanceId || view.level != slot.gem.level) {
                return json{ { "pending", true } };
            }
            json j{ { "pending", false }, { "active", view.active } };
            switch (view.kind) {
            case BuffRuntime::BuffKind::IronWard:
                j["kind"] = "ironWard";
                j["stored"] = FloorTenth(view.storedDamagePoe);
                j["maxStored"] = RoundTenth(view.maxStoredDamagePoe);
                j["releases"] = view.releases;
                break;
            case BuffRuntime::BuffKind::ArcticArmour:
                j["kind"] = "arcticArmour";
                j["stages"] = view.stages;
                j["maxStages"] = view.maxStages;
                j["bursts"] = view.bursts;
                break;
            case BuffRuntime::BuffKind::WindDancer:
            case BuffRuntime::BuffKind::GhostDance:
                j["kind"] = view.kind == BuffRuntime::BuffKind::WindDancer ? "windDancer" : "ghostDance";
                j["stages"] = view.stages;
                j["maxStages"] = view.maxStages;
                j["nextRecoverySec"] = CeilTenth(view.nextRecoverySec);
                j["bursts"] = view.bursts;
                j["recoveries"] = view.recoveries;
                break;
            case BuffRuntime::BuffKind::TimeOfNeed:
                j["kind"] = "timeOfNeed";
                // 매 프레임 바뀌는 값이라 0.1초로 묶어 실시간 푸시가 바뀔 때만 나가게 한다.
                j["nextRecoverySec"] = CeilTenth(view.nextRecoverySec);
                j["recoveries"] = view.recoveries;
                break;
            case BuffRuntime::BuffKind::None:
                // 팩에서 이 레벨의 버프 수치를 읽지 못함(효과 없음)
                j["kind"] = "unavailable";
                break;
            }
            return j;
        }

        void WriteGlory(json& out, const Core::ComputedSkillStats& skill, const Core::StatSnapshot& stats)
        {
            out["gloryCost"] = skill.gloryCost;
            out["gloryCapacity"] = Core::PeriodicGlory::Capacity(stats, skill.gloryCost);
            out["glory"] = std::floor(PassiveRuntime::GloryForSkill(skill.gemInstanceId));
        }

        // 깃발·징표·공물 칸의 상태. 남은 시간은 매 프레임 바뀌므로 1초로 묶어 바뀔 때만 보낸다.
        json BuildSkillBuffJson(Core::PowerKind kind, const Core::SkillSlot& slot, const Core::ComputedSkillStats* computed,
            const SkillBuffRuntime::View& view, const Core::StatSnapshot* snapshot)
        {
            const auto gem = slot.gem.instanceId;
            json j{ { "active", true } };
            switch (kind) {
            case Core::PowerKind::Banner: {
                j["kind"] = "banner";
                if (!snapshot || !computed || computed->gemInstanceId != gem || computed->gemId != slot.gem.gemId) {
                    j["pending"] = true;
                    break;
                }
                j["active"] = computed->auraActive;
                const auto banner = view.BannerFor(gem);
                j["seconds"] = std::ceil(banner.seconds);
                j["inside"] = banner.inside;
                j["lingerSeconds"] = std::ceil(banner.lingerSeconds);
                WriteGlory(j, *computed, *snapshot);
                break;
            }
            case Core::PowerKind::Mark:
            case Core::PowerKind::FreezingMark: {
                const bool cold = kind == Core::PowerKind::FreezingMark;
                unsigned count = 0;
                double seconds = 0.0;
                for (const auto& mark : view.marks) {
                    if ((mark.critBonusPct == 0) != cold) continue;
                    ++count;
                    seconds = std::max(seconds, mark.remaining);
                }
                j["kind"] = "mark";
                j["active"] = count > 0 || (cold && view.coldSeconds > 0);
                j["count"] = count;
                j["seconds"] = std::ceil(seconds);
                if (cold) {
                    j["coldSeconds"] = std::ceil(view.coldSeconds);
                    j["coldGainPct"] = view.coldGainPct;
                }
                break;
            }
            case Core::PowerKind::Sandblast:
                j["kind"] = "sandblast";
                j["seconds"] = std::ceil(SwordSkillRuntime::StormSeconds(gem));
                break;
            case Core::PowerKind::InfernalCry:
            case Core::PowerKind::WhispersOfTheDamned: {
                const bool infernal = kind == Core::PowerKind::InfernalCry;
                const auto cry = WarcryRuntime::GetView(infernal);
                j["kind"] = infernal ? "infernalCry" : "whispers";
                j["remaining"] = cry.remaining;
                j["count"] = cry.enemies;
                j["seconds"] = std::ceil(cry.seconds);
                break;
            }
            default:
                j["kind"] = "offering";
                j["active"] = view.offeringGem == gem;
                j["seconds"] = view.offeringGem == gem ? std::ceil(view.offeringSeconds) : 0.0;
                break;
            }
            return j;
        }

        Core::NativeAttackAugmentStats AttackAugment(const Core::SkillSlot& slot, const Core::StatSnapshot* snap)
        {
            return g_dataPack ? Core::ComputeNativeAttackAugment(slot, *g_dataPack, 1, {},
                                    g_config && g_config->enforceGemRequirements ? snap : nullptr)
                              : Core::NativeAttackAugmentStats{};
        }

        // 칸 하나에 메타·버프 실행 상태를 붙인다(패널 칸 JSON과 실시간 갱신이 같은 모양을 쓴다). 붙였으면 true.
        bool AttachSlotRuntime(json& out, const Core::SkillSlot& slot, std::uint32_t gemGeneration,
            const MetaRuntime::SlotView& metaView, const BuffRuntime::SlotView& buffView,
            const Core::StatSnapshot* snapshot, std::size_t slotIndex, const SkillBuffRuntime::View& skillBuffs,
            const Core::NativeAttackAugmentStats* native = nullptr)
        {
            const auto* computed = snapshot ? &snapshot->slotStats[slotIndex] : nullptr;
            if (gemGeneration < 1 || !slot.occupied || !g_dataPack) {
                return false;
            }
            const auto* def = g_dataPack->FindGem(slot.gem.gemId, gemGeneration);
            if (def && def->kind == Core::GemKind::Trigger && !Core::GemForms::HoldsSkillGem(def->id)) {
                out["meta"] = BuildMetaRuntimeJson(slot, metaView, computed);
                return true;
            }
            if (BuffRuntime::IsBuffGemId(slot.gem.gemId)) {
                out["buff"] = BuildBuffRuntimeJson(slot, buffView);
                return true;
            }
            const auto& id = slot.gem.gemId;
            const auto key = slot.gem.instanceId;
            const auto seconds = [](double value) { return std::ceil(std::max(0.0, value) * 10) / 10; };
            json live = json::object();
            if (id == "attack:MeleeStrike") {
                if (!std::ranges::any_of(slot.gem.socketedGems, [](const auto& child) {
                        return child.gemId == "sup.AncestralCall2";
                    })) return false;
                const double interval = native ? native->supportDamage.ancestralStrikeIntervalSec :
                    AttackAugment(slot, snapshot).supportDamage.ancestralStrikeIntervalSec;
                if (!(interval > 0)) return false;
                out["skillState"] = { { "strikeWait", seconds(NativeAttackRuntime::AncestralWait(key)) },
                    { "strikeInterval", interval } };
                return true;
            }
            if (id == "gem.ProjectedMirage" || id == "gem.IncendiaryShot" || id == "gem.OilGrenade") {
                const auto view = BowCombatRuntime::SkillStatus(id, key);
                live = { { "known", view.known }, { "pending", view.pending }, { "loaded", view.loaded },
                    { "capacity", view.capacity }, { "remaining", seconds(view.remainingSec) },
                    { "active", seconds(view.activeSec) }, { "sprinting", view.sprinting } };
            } else if (Core::DaggerSkills::Identify(id) != Core::DaggerSkills::Kind::None) {
                const auto view = DaggerSkillRuntime::GetView();
                live = { { "hidden", view.hidden }, { "darkness", view.darkness }, { "shades", view.shades },
                    { "detection", std::lround(std::clamp(view.detection, 0.0, 1.0) * 100.0) },
                    { "shadeTime", seconds(view.shadeSeconds) }, { "shadePaused", view.eclipsed },
                    { "eclipse", view.eclipseGem == key },
                    { "drainIn", seconds(view.drainIn) }, { "blades", view.vortexGem == key ? view.blades : 0u },
                    { "channel", view.channel == key }, { "regen", seconds(view.regenerationSeconds) } };
            }
            // A supported strike may also report its own state (e.g. shades and stealth).
            if (computed && computed->gemInstanceId == key &&
                (id == "gem.ScavengedPlating" || id == "gem.ManaRemnants" || id == "gem.Convalescence" ||
                    computed->supportDamage.ancestralStrikeIntervalSec > 0)) {
                const auto view = SpiritRuntime::GetView(key);
                if (id == "gem.ScavengedPlating") {
                    live = { { "plating", view.plating }, { "maximum", snapshot->spirit.plating.maximum },
                        { "defence", RoundHundredth(snapshot->spirit.ArmourFactor(view.plating)) },
                        { "thorns", RoundHundredth(snapshot->spirit.AdditionalThorns(view.plating)) } };
                } else if (id == "gem.ManaRemnants") {
                    live = { { "drops", view.drops }, { "overflow", RoundHundredth(CombatHooks::RemnantMana()) } };
                } else if (id == "gem.Convalescence") {
                    live = { { "recovering", view.recovering },
                        { "cooldown", seconds(g_skillSystem ? g_skillSystem->RemainingCooldown(key) : 0.0) } };
                } else {
                    live["strikeWait"] = seconds(view.strikeWait);
                    live["strikeInterval"] = computed->supportDamage.ancestralStrikeIntervalSec;
                }
            }
            const bool hasState = !live.empty();
            if (hasState) out["skillState"] = std::move(live);
            const auto power = Core::PowerKindOf(slot.gem.gemId);
            if (power == Core::PowerKind::Banner || Core::IsMarkPower(power) || power == Core::PowerKind::Offering ||
                Core::IsWarcryPower(power) || power == Core::PowerKind::Sandblast) {
                out["buff"] = BuildSkillBuffJson(power, slot, computed, skillBuffs, snapshot);
                return true;
            }
            return hasState;
        }

        // 보유 젬을 세대 1 메타 젬 직속 소켓에 넣을 수 없는 사유(SocketSubGem과 같은 문구, 넣을 수 있으면 빈 값).
        std::string MetaSocketBlockText(const std::string& gemId, Core::GemKind kind, std::uint32_t gemGeneration)
        {
            if (!g_dataPack || !g_dataPack->FindGem(gemId, gemGeneration)) {
                return "알 수 없는 젬입니다.";
            }
            return std::string(Core::GemTransaction::Gen1MetaChildGemBlockReason(kind));
        }

        Core::BowSupportBag BowBag(const PlayerGemInventorySnapshot& inv)
        {
            Core::BowSupportBag bag{};
            for (std::size_t i = 0; i < bag.size(); ++i) {
                const auto id = Core::kBowSupports[i];
                for (const auto& stack : inv.plainStacks) {
                    if (stack.gemId == id && stack.count > 0) bag[i].emplace();
                }
                // 같은 젬을 뺐다 다시 끼울 때는 기존 개체를 먼저 쓴다.
                for (const auto& tracked : inv.trackedGems) {
                    if (tracked.gem.gemId != id || !tracked.key.IsValid() ||
                        !tracked.gem.instanceId || !tracked.gem.socketedGems.empty()) continue;
                    if (!bag[i] || !bag[i]->instanceId || tracked.gem.instanceId < bag[i]->instanceId)
                        bag[i] = Core::BowSupportSource{ tracked.key, tracked.gem.instanceId };
                }
            }
            return bag;
        }

        json BowReportJson(const Core::BowShotReport& report)
        {
            if (!report.shotId) return nullptr;
            return { { "slot", report.slot }, { "primary", report.primary }, { "extra", report.extra },
                { "plannedExtra", report.plannedExtra }, { "pending", report.volleyPending },
                { "pierces", report.pierces }, { "hits", report.hits },
                { "multishot", report.multishot }, { "pierce", report.pierce } };
        }

        json BowMenuJson(const Core::BowSupportMenu& menu)
        {
            auto options = json::array();
            for (const auto& option : menu.options) {
                options.push_back({ { "reason", option.reason }, { "arrows", option.arrows },
                    { "pierces", option.pierces }, { "first", option.first }, { "afterPierce", option.afterPierce } });
            }
            return { { "current", menu.current }, { "revision", menu.revision }, { "options", std::move(options) } };
        }

        json BowCostStatus(const std::optional<Core::BowGemStats>& gem, const Core::NativeAttackAugmentStats& augment,
            const Core::StatSnapshot* stats, Core::InputReadiness readiness, const Core::GemInstance& instance)
        {
            const auto view = BowCombatRuntime::DescribeCost(gem, augment, stats);
            const auto display = [](double value) { return std::round(value * 100.0) / 100.0; };
            json result{ {"resourceKnown", view.known}, {"hooksMissing", !BowShotRuntime::HooksInstalled()},
                {"requirementUnmet", stats && readiness == Core::InputReadiness::RequirementNotMet},
                {"notReady", readiness == Core::InputReadiness::NotReady},
                {"magickaCost", display(view.cost.magicka)}, {"healthCost", display(view.cost.health)},
                {"insufficientMagicka", view.insufficientMagicka}, {"insufficientHealth", view.insufficientHealth} };
            result["hail"] = instance.gemId == "gem.HailstormRounds";
            result["snipe"] = instance.gemId == "gem.Snipe";
            if (gem && gem->snipe) {
                result["minDrawSec"] = display(gem->snipe->minimumSec);
                result["perfectSec"] = display(gem->snipe->windowSec);
            }
            if (gem && gem->IsHail()) {
                const auto ammo = BowCombatRuntime::HailStatus(instance.instanceId);
                result["hail"] = true;
                result["loadedBolts"] = ammo.loaded;
                result["capacity"] = ammo.capacity ? ammo.capacity : gem->count;
                result["reloadMs"] = ammo.reloadMs;
                result["extraRain"] = ammo.extra;
            }
            return result;
        }

        // 활은 표시 비용과 부족 여부가 달라질 때만 갱신한다.
        std::string BuildSkillRuntimePayload(const PersistentState& state)
        {
            const auto gemGeneration = SaveLoad::WorldGemGeneration();
            const auto metaViews = MetaRuntime::GetSlotViews();
            const auto buffViews = BuffRuntime::GetBuffViews();
            const auto skillBuffs = SkillBuffRuntime::GetView();
            const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
            json slots = json::array();
            for (std::size_t i = 0; i < state.slots.size(); ++i) {
                json entry{ { "slotIndex", i } };
                const auto& slot = state.slots[i];
                bool include = AttachSlotRuntime(entry, slot, gemGeneration, metaViews[i], buffViews[i],
                    snap.get(), i, skillBuffs);
                if (snap && slot.occupied && snap->slotStats[i].gloryCost > 0.0 &&
                    snap->slotStats[i].gemInstanceId == slot.gem.instanceId &&
                    Core::PowerKindOf(slot.gem.gemId) != Core::PowerKind::Banner) {
                    WriteGlory(entry["glory"], snap->slotStats[i], *snap);
                    include = true;
                }
                if (gemGeneration == 1 && slot.occupied && g_dataPack &&
                    Core::SaveRecord::CanAssignGemToInput(Core::SkillInputSlot::BowRelease, slot.gem.gemId)) {
                    const auto gem = Core::ResolveBowGemStats(*g_dataPack, slot.gem.gemId, slot.gem.level,
                        snap ? snap->requiredAttributeSkillLevels : std::array<int, 3>{},
                        snap ? snap->SkillQuality(slot.gem.quality) : slot.gem.quality);
                    const auto augment = Core::ComputeNativeAttackAugment(slot, *g_dataPack, gemGeneration, {},
                        g_config && g_config->enforceGemRequirements ? snap.get() : nullptr);
                    entry["bow"] = BowCostStatus(gem, augment, snap.get(), BowCombatRuntime::Readiness(slot, snap.get()), slot.gem);
                    if (const auto view = NativeAttackRuntime::DescribeAttackSlot(state, i, snap.get())) {
                        entry["bow"]["weaponMismatch"] = view->weaponMismatch;
                        entry["bow"]["resolved"] = view->resolved;
                        entry["bow"]["resolvedSlot"] = view->resolvedSlot;
                        entry["bow"]["sneakSnipe"] = view->sneakSnipe;
                    }
                    include = true;
                }
                if (include) {
                    entry["gemId"] = slot.gem.gemId;
                    entry["runtimeKey"] = std::to_string(slot.gem.instanceId);
                    slots.push_back(std::move(entry));
                }
            }
            json payload{ { "slots", std::move(slots) } };
            return payload.dump(-1, ' ', false, json::error_handler_t::replace);
        }

        // 원본 공격 칸의 이름과 설명(선택 창·칸 표시가 같이 쓴다).
        constexpr std::string_view NativeAttackNameKo(std::string_view bindingId)
        {
            if (bindingId == "attack:Bow") return "활 발사";
            return bindingId == "attack:MeleeSlam" ? "강공격" : "일반 공격";
        }

        bool StarterEnabled()
        {
            return g_config && g_config->giveStarterGems && g_dataPack && g_queue && !g_uiBuildMismatch &&
                SaveLoad::WorldGemGeneration() == 1 && ModState::AllowsGameplay() &&
                !MapDeviceRuntime::IsUninstallCleanupArmed() &&
                (!SaveLoad::IsTestSessionOpen() || AutoTest::IsDev10Trial());
        }

        Core::StarterContext StarterInputs(RE::PlayerCharacter* player, const PersistentState& state,
            const Core::StatSnapshot& stats, std::span<const Core::NativeSpellDescriptor> spells)
        {
            const auto empty = std::ranges::find(state.slots, false, &Core::SkillSlot::occupied);
            const bool casts = ProxySpellRuntime::HooksInstalled();
            const bool spark = casts && ProjectileRuntime::HasSpellDelivery(1, "gem.Spark") &&
                FormIds::Lookup<RE::BGSProjectile>(FormIds::kProjSpark) &&
                (empty == state.slots.end() ||
                    FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[empty - state.slots.begin()]));
            RE::FormID equipped = 0;
            auto weapon = EquipmentSync::ClassifyHeldWeapon(player, false, &equipped);
            if (weapon.kind != Core::SkyrimWeaponKind::Bow && !Core::IsMeleeWeapon(weapon.kind)) {
                RE::FormID offHand = 0;
                const auto left = EquipmentSync::ClassifyHeldWeapon(player, true, &offHand);
                if (Core::IsMeleeWeapon(left.kind)) {
                    weapon = left;
                    equipped = offHand;
                }
            }
            return { *g_dataPack, stats, g_queue->CurrentGeneration(), weapon, spells, StarterEnabled(),
                g_config->enforceGemRequirements, BowShotRuntime::HooksInstalled(),
                CombatHooks::ArePhysicalHitHooksInstalled(), casts, spark, [](std::string_view id) {
                    const auto form = Core::GemForms::ActiveForm(1, id);
                    return form && FormIds::Lookup<RE::TESObjectMISC>(form);
                }, equipped };
        }

        json StarterJson(RE::PlayerCharacter* player, const PersistentState& state, const Core::StatSnapshot& stats,
            const PlayerGemInventorySnapshot& bag, std::span<const Core::NativeSpellDescriptor> spells)
        {
            if (!StarterEnabled() || stats.gemGeneration != 1 ||
                state.starterGrantedIds.size() != state.starterInstances.size()) return nullptr;
            const auto next = Core::NextStarterChoice(state);
            json data{ { "next", next }, { "received", json::array() }, { "options", json::array() },
                { "links", json::array() } };
            const auto ctx = StarterInputs(player, state, stats, spells);
            const auto describe = [&](const Core::StarterOption& opt) {
                std::string target;
                if (Core::IsNativeAttackId(opt.binding)) target = NativeAttackNameKo(opt.binding);
                else if (const auto sp = std::ranges::find(spells, opt.binding, &Core::NativeSpellDescriptor::bindingId);
                    sp != spells.end()) target = sp->displayName;
                else target = DisplayGemName(opt.binding);
                return json{ { "id", opt.id }, { "name", DisplayGemName(opt.id) }, { "help", GemHelp(opt.id, 1) }, { "binding", opt.binding },
                    { "target", target }, { "slot", opt.slot }, { "newSlot", opt.newSlot }, { "revision", opt.revision } };
            };
            if (next) {
                for (const auto& opt : Core::StarterOptions(state, ctx)) data["options"].push_back(describe(opt));
            }
            for (std::size_t i = 0; i < state.starterInstances.size(); ++i) {
                const auto instance = state.starterInstances[i];
                const auto& id = state.starterGrantedIds[i];
                const auto found = std::ranges::find_if(bag.trackedGems, [&](const auto& entry) {
                    return entry.gem.instanceId == instance && entry.gem.gemId == id && entry.key.IsValid();
                });
                const bool inBag = found != bag.trackedGems.end();
                data["received"].push_back({ { "id", id }, { "name", DisplayGemName(id) }, { "inBag", inBag } });
                if (!inBag || !found->gem.socketedGems.empty()) continue;
                for (const auto& opt : Core::StarterOptions(state, ctx, instance)) {
                    auto link = describe(opt);
                    link["ownerFormId"] = found->key.ownerFormId;
                    link["uniqueId"] = found->key.uniqueId;
                    data["links"].push_back(std::move(link));
                }
            }
            return data;
        }

        void AddGemHelp(json& dest, const Core::GemInstance& gem, const Core::StatSnapshot* snap)
        {
            auto level = gem.level;
            if (snap && g_dataPack && snap->gemGeneration == 1) {
                if (const auto* def = g_dataPack->FindGem(gem.gemId, 1)) {
                    level = def->CalculationLevel(gem.level, snap->requiredAttributeSkillLevels);
                    if (level > gem.level) dest["effectiveLevel"] = level;
                }
            }
            dest["help"] = GemHelp(gem.gemId, level, snap ? snap->SkillQuality(gem.quality) : gem.quality);
            if (auto effect = GemEffect(gem.gemId, level); !effect.empty()) dest["effect"] = std::move(effect);
            if (g_dataPack && g_dataPack->FiresBolts(gem.gemId)) dest["firesBolts"] = true;
        }

        json SerializeGemInstance(const Core::GemInstance& gem, const Core::StatSnapshot* snap,
            std::uint32_t depth = 0, std::optional<std::uint8_t> slotIndex = std::nullopt)
        {
            json j;
            j["instanceId"] = gem.instanceId;
            // Preserve the exact 64-bit identity in JS without changing the existing command schema.
            if (depth == 0) j["runtimeKey"] = std::to_string(gem.instanceId);
            j["gemId"] = gem.gemId;
            j["level"] = gem.level;
            j["xp"] = gem.xp;
            const auto gemGeneration = SaveLoad::WorldGemGeneration();
            j["reqXp"] = gemGeneration == 0 ? Core::KillTracker::RequiredXpForNextGemLevel(gem.level) : 0;
            j["socketCount"] = gem.socketCount;

            if (depth == 0 && gemGeneration >= 1 && Core::IsNativeSpellId(gem.gemId)) {
                const auto bound = slotIndex ? NativeSpellRuntime::FindBoundSlot(*slotIndex) : std::nullopt;
                const auto descOpt = bound
                    ? std::optional<Core::NativeSpellDescriptor>(bound->desc)
                    : NativeSpellRuntime::DescribeBindingId(gem.gemId);
                j["kind"] = "nativeSpell";
                j["name"] = descOpt ? descOpt->displayName : gem.gemId;
                j["school"] = descOpt ? descOpt->schoolName : std::string();
                j["tags"] = descOpt ? NativeDescriptorTagsJson(*descOpt) : json::array();
                j["reason"] = descOpt ? "" : "로드 순서에서 주문을 찾을 수 없음";

                json children = json::array();
                for (std::size_t i = 0; i < gem.socketedGems.size(); ++i) {
                    auto child = SerializeGemInstance(gem.socketedGems[i], snap, depth + 1);
                    if (bound && i < bound->aug.supportRows.size()) {
                        child["hasTarget"] = bound->aug.supportRows[i].applied;
                        child["statusReason"] = bound->aug.supportRows[i].reason;
                    }
                    children.push_back(std::move(child));
                }
                j["socketedGems"] = std::move(children);
                return j;
            }

            // P4b-3(결정 299): 메타 젬에 담긴 스카이림 원본 주문. 실물·레벨·소켓이 없다(F0).
            if (depth >= 1 && gemGeneration >= 1 && Core::IsNativeSpellId(gem.gemId)) {
                const auto descOpt = NativeSpellRuntime::DescribeBindingId(gem.gemId);
                j["kind"] = "nativeSpell";
                j["name"] = descOpt ? descOpt->displayName : gem.gemId;
                j["school"] = descOpt ? descOpt->schoolName : std::string();
                j["tags"] = descOpt ? NativeDescriptorTagsJson(*descOpt) : json::array();
                j["reason"] = descOpt ? "" : "로드 순서에서 주문을 찾을 수 없음";
                j["socketedGems"] = json::array();
                return j;
            }

            // P4b-4 R1(결정 320): 스킬 칸에 연결한 원본 일반·강공격. 실물 젬이 없고 보조만 꽂는다.
            if (depth == 0 && gemGeneration >= 1 && Core::IsNativeAttackId(gem.gemId)) {
                j["kind"] = "nativeAttack";
                j["name"] = NativeAttackNameKo(gem.gemId);
                j["help"] = NativeAttackHelpKo(gem.gemId);
                j["reason"] = "";
                json children = json::array();
                for (const auto& child : gem.socketedGems) {
                    children.push_back(SerializeGemInstance(child, snap, depth + 1));
                }
                j["socketedGems"] = std::move(children);
                return j;
            }

            j["name"] = DisplayGemName(gem.gemId);
            AddGemHelp(j, gem, depth == 0 ? snap : nullptr);
            j["reason"] = Core::GemForms::UseReasonText(Core::GemForms::ClassifyUse(gemGeneration, gem.gemId).reason);
            Core::GemKind kind = Core::GemKind::Unknown;
            if (g_dataPack) {
                if (const auto* def = g_dataPack->FindGem(gem.gemId, gemGeneration)) {
                    kind = def->kind;
                }
            }
            j["kind"] = GemKindStr(kind);

            // 발동 젬 안 주문(IceNova/ShockNova)의 사전 계산 스탯도 함께 직렬화해 UI에 표시한다.
            if (snap) {
                if (const auto it = snap->triggeredSpellStats.find(gem.instanceId); it != snap->triggeredSpellStats.end()) {
                    j["computed"] = SerializeComputedStats(it->second, *snap, true);
                }
            }

            json children = json::array();
            if (depth < 3) {
                // 결정 269: 세대 1 메타 젬은 주문과 보조를 한 묶음으로 담는다. 보조마다 적용 대상이 있는지 보인다.
                const bool gen1Meta = gemGeneration >= 1 && g_dataPack &&
                    (kind == Core::GemKind::Trigger || Core::GemForms::HoldsSkillGem(gem.gemId));
                const auto nativeChildTypes = gen1Meta ? NativeMetaChildTypesLookup() : Core::NativeSpellTypesLookup{};
                for (std::size_t i = 0; i < gem.socketedGems.size(); ++i) {
                    const auto& linked = gem.socketedGems[i];
                    auto child = SerializeGemInstance(linked, snap, depth + 1);
                    if (gen1Meta && gem.gemId == "gem.ProjectedMirage" && snap && slotIndex && g_config &&
                        child.contains("computed") && BowShotRuntime::HooksInstalled()) {
                        const bool req = g_config->enforceGemRequirements;
                        if (const auto attack = Core::MirageAttackSlot(gem, *slotIndex, *g_dataPack, *snap, req);
                            attack && attack->gem.instanceId == linked.instanceId) {
                            const auto stats = Core::ResolveBowGemStats(*g_dataPack, linked.gemId, linked.level,
                                snap->requiredAttributeSkillLevels, snap->SkillQuality(linked.quality));
                            if (stats) {
                                const auto supports = Core::MirageAttackSupports(*attack, *g_dataPack, *snap, req);
                                const auto quote = BowCombatRuntime::DescribeCost(stats, supports, snap, true);
                                if (quote.known) child["shotCost"] = {
                                    {"magicka", quote.cost.magicka}, {"health", quote.cost.health} };
                            }
                        }
                    }
                    if (gen1Meta && gem.gemId == "gem.Pounce" && snap &&
                        Core::GemForms::AllowedMetaSkill(gem.gemId, linked.gemId) && !child.contains("computed")) {
                        const auto* mark = g_dataPack->FindGem(linked.gemId, gemGeneration);
                        const auto* level = mark ? mark->GetLevel(linked.level) : nullptr;
                        child["reason"] = level && g_config && g_config->enforceGemRequirements &&
                            !Core::MeetsGemRequirements(*level, *snap) ? "징표 요구치 미달" : "징표 발동 불가";
                    }
                    if (gen1Meta && child["kind"] == "support") {
                        const auto status = Core::GemTransaction::EvaluateMetaSocketSupport(
                            gem, i, *g_dataPack, gemGeneration, nativeChildTypes);
                        child["hasTarget"] = status.hasTarget;
                        child["statusReason"] = status.statusReason;
                    }
                    children.push_back(std::move(child));
                }
            }
            j["socketedGems"] = std::move(children);
            return j;
        }

        json SerializeFormattedCard(const Core::FormattedItemCard& card)
        {
            auto serializeLines = [](const std::vector<Core::FormattedAffixLine>& lines) {
                json arr = json::array();
                for (const auto& a : lines) {
                    arr.push_back(json{
                        { "type", a.type == Core::AffixType::Prefix ? "prefix" : "suffix" },
                        { "tier", a.tier },
                        { "tierBadge", a.tierBadge },
                        { "textKo", a.textKo }
                    });
                }
                return arr;
            };
            return json{
                { "title", card.title },
                { "uniqueId", card.uniqueId },
                { "rarity", RarityStr(card.rarity) },
                { "rarityBadge", card.rarityBadge },
                { "itemLevel", card.itemLevel },
                { "slotLabel", card.slotLabel },
                { "requirementMet", card.requirementMet },
                { "requirementText", card.requirementText },
                { "baseStatLines", card.baseStatLines },
                { "implicitLines", serializeLines(card.implicitLines) },
                { "affixLines", serializeLines(card.affixLines) }
            };
        }

        void BuildCanApplyOrbData(
            const Core::PoEItemRecord* existingRecord,
            Core::TokenSlotGroup slotGroup,
            Core::DefenseSubtype defenseSubtype,
            const std::string& weaponTag,
            bool isAmulet,
            std::uint32_t baseFormId,
            std::uint32_t exileLevel,
            json& outFlags,
            json& outReasons,
            std::uint8_t jewelColor = 0)
        {
            outFlags = json::array();
            outReasons = json::array();
            if (!g_itemData || !g_itemData->IsLoaded()) {
                for (std::size_t i = 0; i < Core::kCurrencyKindCount; ++i) {
                    outFlags.push_back(false);
                    outReasons.push_back("아이템 데이터가 로드되지 않았습니다.");
                }
                return;
            }
            // 제작 실행(CraftingRuntime::ApplyOrbToItem)과 같은 지도 게이트: 꺼져 있으면 어떤 오브도 적용 불가로 보인다.
            if (slotGroup == Core::TokenSlotGroup::Map && !Core::AllowsMapItemCrafting(Core::ActiveContentFeatures())) {
                for (std::size_t i = 0; i < Core::kCurrencyKindCount; ++i) {
                    outFlags.push_back(false);
                    outReasons.push_back("지도 아이템 제작은 아직 열리지 않았습니다.");
                }
                return;
            }
            Core::PoEItemRecord tmp;
            const Core::PoEItemRecord* rec = existingRecord;
            if (!rec) {
                tmp.rarity = Core::ItemRarity::Normal;
                std::uint32_t fallbackIlvl = std::clamp<std::uint32_t>(exileLevel, 1u, 100u);
                if (slotGroup == Core::TokenSlotGroup::Map) {
                    const auto localId = FormIds::ResolveLocalFormIdIfOurs(baseFormId);
                    if (const auto tier = FormIds::MapTierFromLocalFormId(localId); tier.has_value()) {
                        fallbackIlvl = Core::MapSystem::MonsterLevelForTier(*tier);
                    }
                }
                tmp.itemLevel = fallbackIlvl;
                tmp.baseFormId = baseFormId;
                tmp.slotGroup = slotGroup;
                tmp.defenseSubtype = defenseSubtype;
                tmp.isAmulet = isAmulet;
                tmp.jewelColor = jewelColor;
                tmp.weaponTag = weaponTag;
                rec = &tmp;
            }
            const auto tags = Core::ItemData::BuildItemTags(
                rec->slotGroup, rec->defenseSubtype, rec->weaponTag, rec->isAmulet, rec->jewelColor);
            for (std::size_t i = 0; i < Core::kCurrencyKindCount; ++i) {
                const auto kind = static_cast<Core::CurrencyKind>(i);
                const auto chk = Core::ItemCrafting::CanApplyOrb(kind, *rec, tags, *g_itemData);
                outFlags.push_back(chk.IsOk());
                outReasons.push_back(chk.IsOk() ? std::string() : chk.message);
            }
        }

        // UI가 화폐 행동을 고를 때 쓰는 짧은 이름(core 열거형과 1:1).
        [[nodiscard]] std::string_view Gen1CurrencyActionCode(Core::Gen1CurrencyAction action) noexcept
        {
            switch (action) {
            case Core::Gen1CurrencyAction::Identify:  return "identify";
            case Core::Gen1CurrencyAction::Transmute: return "transmute";
            case Core::Gen1CurrencyAction::Augment:   return "augment";
            case Core::Gen1CurrencyAction::Regal:     return "regal";
            case Core::Gen1CurrencyAction::Alchemy:   return "alchemy";
            case Core::Gen1CurrencyAction::Chaos:     return "chaos";
            case Core::Gen1CurrencyAction::Exalt:     return "exalt";
            case Core::Gen1CurrencyAction::Annul:     return "annul";
            case Core::Gen1CurrencyAction::Divine:    return "divine";
            case Core::Gen1CurrencyAction::Chance:    return "chance";
            case Core::Gen1CurrencyAction::Jeweller:  return "jeweller";
            case Core::Gen1CurrencyAction::Regret:    return "regret";
            }
            return "unknown";
        }

        using Core::Gen1CharmTriggerText;

        // 팩의 효과 원문(영어)을 화면용 한국어 문장으로. 수치는 팩 값을 쓴다.
        std::string Gen1CharmEffectText(const Core::Gen1CharmDefinition& charm, double amount)
        {
            using Kind = Core::Gen1CharmEffectKind;
            const auto value = std::format("{:g}", std::round(amount * 10.0) / 10.0);
            switch (charm.effect.kind) {
                case Kind::ImmuneFreeze: return "빙결 면역";
                case Kind::ImmuneBleed: return "출혈 면역";
                case Kind::ImmunePoison: return "중독 면역";
                case Kind::ImmuneIgnite: return "점화 면역";
                case Kind::ImmuneShock: return "감전 면역";
                case Kind::CannotBeStunned: return "비틀거리지 않음";
                case Kind::IgnoreSlows: return "감속 무시";
                case Kind::FireResist: return "화염 저항 +" + value + "%";
                case Kind::ColdResist: return "냉기 저항 +" + value + "%";
                case Kind::LightningResist: return "번개 저항 +" + value + "%";
                case Kind::ChaosResist: return "카오스 저항 +" + value + "%";
                case Kind::ItemRarity: return "아이템 희귀도 " + value + "% 증가";
            }
            return charm.buffText;
        }

        std::string Gen1CharmEffectText(const Core::Gen1CharmDefinition& charm)
        {
            return Gen1CharmEffectText(charm, charm.effect.value);
        }

        RE::TESObjectMISC* CharmForm(std::string_view charmId)
        {
            const auto localId = Core::Gen1CharmLocalFormId(charmId);
            return localId ? FormIds::Lookup<RE::TESObjectMISC>(*localId) : nullptr;
        }

        json BuildGen1CharmsPayload(RE::PlayerCharacter* player, bool charmsEnabled)
        {
            const auto* system = Gen1CharmRuntime::System();
            const auto views = system ? system->SlotViews()
                                      : std::array<Core::Gen1CharmSystem::SlotView, Core::kMaxGen1CharmSlots>{};
            std::size_t unlocked = 0;
            json slots = json::array();
            for (std::size_t i = 0; i < views.size(); ++i) {
                const auto& view = views[i];
                const auto* charm = g_gen1Items->FindCharm(view.charmId);
                const auto* form = charm ? CharmForm(view.charmId) : nullptr;
                unlocked += charmsEnabled && view.unlocked;
                slots.push_back({
                    { "slotIndex", i },
                    { "charmId", view.charmId },
                    { "baseFormId", form ? form->GetFormID() : 0u },
                    { "name", charm ? charm->nameKo.value_or(charm->nameEn) : view.charmId },
                    { "charges", std::floor(view.charges) },
                    { "chargesMax", view.chargesMax },
                    { "chargesUsed", view.chargesUsed },
                    { "remainingSec", charmsEnabled ? view.remainingSec : 0.0 },
                    { "durationSec", view.durationSec },
                    { "effectText", charm ? Gen1CharmEffectText(*charm) : std::string{} },
                    { "triggerText", charm ? Gen1CharmTriggerText(charm->trigger) : std::string_view{} },
                });
            }

            json bag = json::array();
            if (charmsEnabled) {
                const auto counts = player->GetInventoryCounts([](RE::TESBoundObject& object) {
                    return object.Is(RE::FormType::Misc) &&
                        Core::Gen1CharmIdFromLocalFormId(FormIds::ResolveLocalFormIdIfOurs(object.GetFormID())).has_value();
                });
                for (const auto& [id, charm] : g_gen1Items->Charms()) {
                    auto* form = CharmForm(id);
                    const auto count = counts.find(form);
                    if (!form || count == counts.end() || count->second <= 0) {
                        continue;
                    }
                    bag.push_back({
                        { "charmId", id },
                        { "baseFormId", form->GetFormID() },
                        { "name", charm.nameKo.value_or(charm.nameEn) },
                        { "count", count->second },
                        { "dropLevel", charm.dropLevel },
                        { "triggerText", Gen1CharmTriggerText(charm.trigger) },
                        { "effectText", Gen1CharmEffectText(charm) },
                    });
                }
            }
            return { { "unlockedSlots", unlocked }, { "slots", std::move(slots) }, { "bag", std::move(bag) } };
        }

        json BuildGen1GearPayload(RE::PlayerCharacter* player, std::uint32_t exileLevel,
            const Core::StatSnapshot* snap, std::int32_t wisdomCount)
        {
            json equipped = json::array();
            const auto metas = EquipmentSync::GetCurrentGearMeta();
            const auto slots = EquipmentSync::GetCurrentGearSnapshot();
            for (std::size_t i = 0; i < metas.size(); ++i) {
                const auto& meta = metas[i];
                if (!meta.occupied) {
                    continue;
                }
                std::optional<json> card;
                if (meta.gen1Record) {
                    card = Core::BuildGen1EquipmentPayload(*g_gen1Items, *meta.gen1Record, meta.gen1ArmourScale);
                }
                if (!card && meta.gen1Category) {
                    card = Core::BuildGen1EquipmentPayload(*g_gen1Items, *meta.gen1Category, exileLevel, meta.gen1ArmourScale);
                }
                equipped.push_back({
                    { "slotIndex", i },
                    { "slotLabel", EquipSlotLabelKo(static_cast<Core::EquipSlot>(i)) },
                    { "baseFormId", meta.baseFormId },
                    { "uniqueId", meta.key.uniqueId },
                    { "displayName", meta.displayName },
                    { "art", EquipmentSync::EquipmentArt(meta.baseFormId) },
                    { "tracked", meta.gen1Record.has_value() },
                    { "requirementMet", !snap || !snap->gearSlotReqFailed[i] },
                    { "weaponAttackRate", slots[i].baseWeaponAttackRate },
                    { "item", card ? std::move(*card) : json(nullptr) }
                });
            }

            json bag = json::array();
            const auto playerId = player->GetFormID();
            const auto features = Core::ActiveContentFeatures();
            const bool crafting = features.crafting;
            json ring2Candidates = json::array();
            json beltCandidates = json::array();
            const auto virtualSlot = [&](Core::EquipSlot slot) -> json {
                const auto& meta = metas[static_cast<std::size_t>(slot)];
                const auto card = meta.gen1Record
                    ? Core::BuildGen1EquipmentPayload(*g_gen1Items, *meta.gen1Record) : std::nullopt;
                return {
                    { "occupied", meta.occupied },
                    { "baseFormId", meta.baseFormId },
                    { "uniqueId", meta.key.uniqueId },
                    { "item", card ? *card : json(nullptr) }
                };
            };
            // 인벤토리는 한 번만 훑어 기록 있는 장비와 기록 없는 장비(화폐 제작이 켜졌을 때) 목록에 같이 쓴다.
            // P5-3(결정 358): 기록 없는 가방 장비는 처음 화폐를 쓰면 곡선 베이스로 기록이 생긴다. 카드는 장착 칸의 미추적 장비와
            // 같게 유배자 레벨 곡선 베이스로 그린다. 엔진이 고유 ID만 붙이고 세대 1 기록이 없는 장비도 기록 없는 장비다.
            // 고유 ID가 없는 개체(겹친 묶음·따로 떨어진 개체)는 같은 폼끼리 한 줄로 합친다(UI가 폼·고유 번호로 고르므로).
            std::vector<json> untrackedRows;
            std::unordered_map<RE::FormID, std::size_t> plainRowByForm;
            for (const auto& entry : CraftingRuntime::ListPlayerCraftableItems(player)) {
                const auto record = entry.uniqueId != 0
                    ? ItemTracker::FindGen1ByKey({ playerId, entry.uniqueId }, entry.baseFormId)
                    : std::nullopt;
                auto* form = RE::TESForm::LookupByID<RE::TESBoundObject>(entry.baseFormId);
                const auto scale = EquipmentSync::ArmourScale(form, entry.temperHealth);
                if (record) {
                    if (auto card = Core::BuildGen1EquipmentPayload(*g_gen1Items, *record, scale)) {
                        json row{
                            { "baseFormId", entry.baseFormId },
                            { "uniqueId", entry.uniqueId },
                            { "displayName", entry.displayName },
                            { "art", EquipmentSync::EquipmentArt(entry.baseFormId) },
                            { "isJewel", record->itemClass == Core::Gen1ItemClass::Jewel },
                            { "equipped", entry.equipped },
                            { "item", std::move(*card) }
                        };
                        if (crafting && features.virtualSlots && !entry.equipped) {
                            const auto* base = g_gen1Items->FindBase(record->baseId);
                            if (base && base->family == Core::Gen1ItemFamily::Ring &&
                                entry.equipSlot == Core::EquipSlot::Ring1) {
                                ring2Candidates.push_back(row);
                            } else if (base && base->family == Core::Gen1ItemFamily::Belt &&
                                Core::Gen1BeltBaseIdFromLocalFormId(
                                    FormIds::ResolveLocalFormIdIfOurs(entry.baseFormId)) == record->baseId) {
                                beltCandidates.push_back(row);
                            }
                        }
                        bag.push_back(std::move(row));
                    }
                    continue;
                }
                if (!crafting || entry.equipped) {
                    continue;
                }
                if (entry.uniqueId == 0) {
                    if (const auto it = plainRowByForm.find(entry.baseFormId); it != plainRowByForm.end()) {
                        auto& row = untrackedRows[it->second];
                        row["count"] = row["count"].get<std::int32_t>() + entry.count;
                        continue;
                    }
                }
                const auto category = form ? EquipmentSync::ClassifyGen1Equipment(form) : std::nullopt;
                auto card = category ? Core::BuildGen1EquipmentPayload(*g_gen1Items, *category, exileLevel, scale) : std::nullopt;
                if (!card) {
                    continue;  // 장신구·벨트처럼 곡선 베이스가 없는 것은 감정해야만 PoE 장비가 된다.
                }
                if (entry.uniqueId == 0) {
                    plainRowByForm.emplace(entry.baseFormId, untrackedRows.size());
                }
                untrackedRows.push_back({
                    { "baseFormId", entry.baseFormId },
                    { "uniqueId", entry.uniqueId },
                    { "displayName", entry.displayName },
                    { "art", EquipmentSync::EquipmentArt(entry.baseFormId) },
                    { "equipped", false },
                    { "tracked", false },
                    { "count", entry.count },
                    { "item", std::move(*card) }
                });
            }
            for (auto& row : untrackedRows) {
                bag.push_back(std::move(row));
            }

            // P5-3: 장비에 쓰는 화폐와 쥬얼러(콘텐츠 ID, 보유 수). 감정 주문서·후회의 오브는 각자 자리(감정·트리)에서 쓴다.
            // 보유 수는 화폐 폼 전부를 한 번의 인벤토리 조회로 센다(패널은 0.25초마다 갱신됨).
            json currencies = json::array();
            json jewellers = json::array();
            if (crafting) {
                using Action = Core::Gen1CurrencyAction;
                std::unordered_map<std::string_view, RE::TESBoundObject*> formById;
                std::unordered_set<const RE::TESBoundObject*> forms;
                for (const auto& [currencyId, currency] : g_gen1Items->Currencies()) {
                    if (currency.action == Action::Identify || currency.action == Action::Regret) {
                        continue;
                    }
                    const auto local = Core::Gen1CurrencyLocalFormId(currency.id);
                    auto* form = local ? FormIds::Lookup<RE::TESObjectMISC>(*local) : nullptr;
                    formById.emplace(currencyId, form);
                    if (form) {
                        forms.insert(form);
                    }
                }
                const auto counts = player->GetInventoryCounts([&](RE::TESBoundObject& obj) { return forms.contains(&obj); });
                for (const auto& [currencyId, currency] : g_gen1Items->Currencies()) {
                    const auto formIt = formById.find(currencyId);
                    if (formIt == formById.end()) {
                        continue;
                    }
                    const auto countIt = formIt->second ? counts.find(formIt->second) : counts.end();
                    json row{
                        { "id", currency.id },
                        { "name", currency.nameKo.value_or(currency.nameEn) },
                        { "count", countIt != counts.end() ? countIt->second : 0 },
                        { "dropLevel", currency.dropLevel },
                        { "minModLevel", currency.minModLevel.value_or(0) },
                    };
                    if (currency.action == Action::Jeweller) {
                        row["targetSockets"] = currency.targetSockets.value_or(0);
                        jewellers.push_back(std::move(row));
                    } else {
                        row["action"] = Gen1CurrencyActionCode(currency.action);
                        currencies.push_back(std::move(row));
                    }
                }
            }

            // 쥬얼러 대상: 스킬 칸의 루트 젬(메타 포함)과 가방의 추적 스킬 젬. 거절(메타에 담김 등)은 미리 보기가 알린다.
            json gemTargets = json::array();
            if (crafting) {
                const auto state = SaveLoad::GetStateCopy();
                for (std::size_t i = 0; i < state.slots.size(); ++i) {
                    const auto& slot = state.slots[i];
                    if (!slot.occupied || Core::IsNativeAttackId(slot.gem.gemId)) {
                        continue;  // 스카이림 원본 공격 연결은 쥬얼러 대상이 아니다(결정 386 ④)
                    }
                    gemTargets.push_back({
                        { "kind", "slot" },
                        { "slotIndex", i },
                        { "bagUniqueId", 0 },
                        { "gemId", slot.gem.gemId },
                        { "name", SerializeGemInstance(slot.gem, nullptr, 0, static_cast<std::uint8_t>(i)).value("name", slot.gem.gemId) },
                        { "level", slot.gem.level },
                        { "socketCount", slot.gem.socketCount },
                    });
                }
                for (const auto& tracked : GemInventory::ListPlayerGems(player).trackedGems) {
                    if (tracked.key.uniqueId == 0) {
                        continue;
                    }
                    const auto* def = g_dataPack->FindGem(tracked.gem.gemId, SaveLoad::WorldGemGeneration());
                    if (def && def->isSupport) {
                        continue;  // 보조 젬에는 쥬얼러 오브를 쓸 수 없다
                    }
                    gemTargets.push_back({
                        { "kind", "bag" },
                        { "slotIndex", -1 },
                        { "bagUniqueId", tracked.key.uniqueId },
                        { "gemId", tracked.gem.gemId },
                        { "name", DisplayGemName(tracked.gem.gemId) },
                        { "level", tracked.gem.level },
                        { "socketCount", tracked.gem.socketCount },
                    });
                }
            }

            json tokens = json::array();
            for (const auto& form : Core::ItemForms::kJewelForms) {
                auto* misc = FormIds::Lookup<RE::TESObjectMISC>(form.localFormId);
                if (!misc) continue;
                const auto count = UniqueIdUtil::CountRemovablePlainItems(player, misc);
                if (count <= 0) continue;
                tokens.push_back({ { "jewelFormId", misc->GetFormID() }, { "baseId", form.contentId }, { "count", count },
                    { "displayName", std::format("미감정 {}", misc->GetName()) }, { "canIdentify", wisdomCount > 0 },
                    { "disabledReason", wisdomCount > 0 ? "" : "감정 주문서가 부족합니다." } });
            }
            for (const auto& token : CraftingRuntime::ListPlayerTokens(player)) {
                const auto reason = CraftingRuntime::IdentifyTokenDisabledReason(player, token);
                tokens.push_back({
                    { "tier", token.tier },
                    { "rarity", RarityStr(token.rarity) },
                    { "rarityCode", static_cast<std::uint8_t>(token.rarity) },
                    { "slotGroup", static_cast<std::uint8_t>(token.slotGroup) },
                    { "slotLabel", token.isUniqueToken ? "고유" : TokenSlotGroupLabelKo(token.slotGroup) },
                    { "isUniqueToken", token.isUniqueToken },
                    { "count", token.count },
                    { "displayName", token.displayName },
                    { "canIdentify", reason.empty() },
                    { "disabledReason", reason }
                });
            }
            auto charms = BuildGen1CharmsPayload(player, features.charms);
            // 결정 571: 가진 장비는 게임의 3D로 찍는다. 지금 보이는 것은 페이지가 gearShown으로 알리고, 나머지는 이 순서로 찍는다.
            std::vector<RE::FormID> pictured;
            const auto addPictured = [&](const json& rows, const char* key) {
                for (const auto& row : rows) {
                    pictured.push_back(row.value(key, RE::FormID{ 0 }));
                }
            };
            addPictured(equipped, "baseFormId");
            addPictured(charms["slots"], "baseFormId");
            addPictured(bag, "baseFormId");
            addPictured(tokens, "jewelFormId");
            addPictured(charms["bag"], "baseFormId");
            GearPictures::SetOwned(std::move(pictured));
            return {
                { "equippedSlots", std::move(equipped) },
                { "bagItems", std::move(bag) },
                { "tokens", std::move(tokens) },
                { "wisdomCount", wisdomCount },
                { "crafting", crafting },
                { "currencies", std::move(currencies) },
                { "jewellers", std::move(jewellers) },
                { "gemTargets", std::move(gemTargets) },
                { "maxGemSockets", Core::kMaxGemSockets },
                { "charms", std::move(charms) },
                { "virtual", {
                    { "ring2", virtualSlot(Core::EquipSlot::Ring2) },
                    { "belt", virtualSlot(Core::EquipSlot::Belt) },
                    { "engineRing2", GridProvider::UsesEngineRings() },
                    { "ring2Candidates", std::move(ring2Candidates) },
                    { "beltCandidates", std::move(beltCandidates) },
                } }
            };
        }

        // 연결한 원본 주문 칸의 수치. 지금 값과 보조를 더 끼웠을 때의 값이 같은 함수를 쓴다(결정 557).
        json NativeSpellStatsJson(const Core::NativeSpellDescriptor& desc, const Core::NativeSpellAugmentStats& a,
            const Core::StatSnapshot* snap)
        {
            double maxPen = 0.0;
            for (const double p : a.penetrationPct) {
                maxPen = std::max(maxPen, p);
            }
            // 결정 410: 연결한 원본 주문이 받는 패시브·장비의 증가.
            const auto element = Core::NativeSpellElement(desc);
            const double passiveMult = Core::NativeIncreaseMult(Core::NativeSpellBasePacket(element, 1.0), snap, a.hitKind);
            const auto critical = Core::ResolveNativeSpellCritical(a, snap);
            return json{
                { "damageMult", RoundHundredth(a.damageMult * passiveMult) },
                { "passiveDamageMult", RoundHundredth(passiveMult) },
                { "areaDamageMult", RoundHundredth(a.areaDamageMult) },
                { "critPct", RoundTenth(critical.chancePct) },
                { "cannotCrit", a.cannotCrit },
                { "additionalProjectiles", a.additionalProjectiles },
                { "pierceCount", a.pierceCount },
                { "pierceChancePct", std::round(a.pierceChancePct) },
                { "forkEnabled", a.forkEnabled },
                { "chainCount", a.chainCount },
                { "afterChainDamageMult", a.afterChainDamageMult },
                { "echoCascades", a.echoCascades },
                { "maxSeals", a.maxSeals },
                { "castSpeedMult", RoundHundredth(Core::NativeCastSpeedMult(a, snap, element)) },
                { "areaMult", RoundHundredth(a.areaMult) },
                { "manaCostMult", RoundHundredth(a.manaCostMult) },
                { "manaCostFloor", a.manaCostFloor },
                { "continuousCost", !desc.isRepeatable },
                { "penetrationPct", std::round(maxPen) },
                // 결정 297: 갈래 투사체·관통한 뒤·촉발 반복이 받는 적중 배율, 원본 주문에 적용되지 않는 범위 크기 보조
                { "forkedDamageMult", RoundHundredth(a.forkedDamageMult) },
                { "piercedEnemyDamageMult", RoundHundredth(a.piercedEnemyDamageMult) },
                { "repeatDamageMult", RoundHundredth(a.repeatDamageMult) },
                { "isSealedSkill", a.isSealedSkill },
                { "areaSizeIgnored", Core::NativeAreaSizeSupportIgnored(a) }
            };
        }

        // 원본 공격과 활 스킬 칸의 수치. 지금 값과 보조를 더 끼웠을 때의 값이 같은 함수를 쓴다(결정 557).
        json NativeAttackStatsJson(RE::PlayerCharacter* player, const Core::SkillSlot& s,
            Core::NativeAttackAugmentStats augment, const std::optional<NativeAttackRuntime::AttackSlotView>& view,
            const Core::StatSnapshot* snap)
        {
            // 결정 410: 연결한 원본 공격이 받는 패시브·장비의 증가(공격 속도는 피해로 환산, 격노 포함).
            const auto passiveMult = [&](const Core::DamagePacket& base, Core::NativeHitKind kind) {
                kind.supportDamage = augment.supportDamage;
                return snap && snap->poe2Passives
                    ? Core::NativeIncreaseMult(base, snap, kind) * snap->NativeAttackFactor(kind.melee) : 1.0;
            };
            const bool bowSlot = view && view->input == Core::SkillInputSlot::BowRelease;
            if (snap && g_dataPack) Core::ApplyLinkedAttackBonuses(augment, s, *g_dataPack, *snap, !bowSlot);
            const auto gem = bowSlot ? Core::ResolveBowGemStats(*g_dataPack, s.gem.gemId, s.gem.level,
                snap ? snap->requiredAttributeSkillLevels : std::array<int, 3>{},
                snap ? snap->SkillQuality(s.gem.quality) : s.gem.quality) : std::nullopt;
            // 결정 554: 지금 든 무기의 옵션, 품질과 다른 장비의 고정 피해. 맞지 않는 무기를 들었으면 1이다.
            Core::WeaponHitScale weaponHit;
            if (snap && snap->poe2Passives && view) {
                const auto kind = EquipmentSync::ClassifyHeldWeapon(player, false).kind;
                const auto* held = player->GetEquippedObject(false);
                const auto& local = snap->weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)];
                if (held && (bowSlot ? kind == (gem && gem->UsesCrossbow() ? Core::SkyrimWeaponKind::Crossbow : Core::SkyrimWeaponKind::Bow) &&
                        EquipmentSync::MatchesRangedEffects(player, held->GetFormID(), local) : Core::IsMeleeWeapon(kind)))
                    weaponHit = snap->NativeWeaponHit(local, true);
                weaponHit.Block(augment.dealNoElemental, augment.dealNoChaos);
            }
            const double weaponDamage = weaponHit.Damage();
            auto meleeHit = weaponHit;
            meleeHit.byType[static_cast<std::size_t>(Core::DamageType::Physical)] *= augment.physicalDamageMult;
            const bool slam = Core::ParseAttackBindingId(s.gem.gemId) == Core::NativeAttackKind::MeleeSlam;
            const bool finalPhysical = !bowSlot && snap && snap->poe2Passives && snap->passiveAilments.choiceRules &&
                augment.physicalDamageMult != 1.0 && meleeHit.Damage() > 0.0;
            // Keep the separate weapon and support lines. The combined preview must
            // apply Heavy Swing to physical damage after conversion, as the hit does.
            const double meleePassive = finalPhysical ?
                weaponDamage / meleeHit.Damage() * passiveMult(weaponHit.Split(1.0), { .attack = true,
                    .melee = true, .area = slam, .physicalMore = augment.physicalDamageMult }) :
                passiveMult(meleeHit.Split(1.0), { .attack = true, .melee = true, .area = slam });
            json attack{
                // 결정 393: 공격 속도 감소는 피해로 환산한 값이 실제 적중 배율이다.
                { "hitDamageMult", RoundHundredth(meleeHit.Damage() * augment.attackSpeedMult * meleePassive) },
                { "weaponDamageMult", RoundHundredth(weaponDamage) },
                { "passiveDamageMult", RoundHundredth(meleePassive) },
                { "costMult", RoundHundredth(augment.costMult * (bowSlot ? augment.supportDamage.finalCostFactor : 1.0)) },
                { "ancestralStrikeIntervalSec", RoundHundredth(augment.supportDamage.ancestralStrikeIntervalSec) },
                { "aftershockChancePct", RoundHundredth(augment.aftershockChancePct) },
                { "ancestralIntervalSec", RoundHundredth(augment.ancestralBoostIntervalSec) },
                { "ancestralDamageMult", RoundHundredth(augment.ancestralBoostDamageMult) },
            };
            if (!view) return attack;
            if (!bowSlot) {
                attack["input"] = view->input == Core::SkillInputSlot::PowerAttack ? "powerAttack" : "normalAttack";
                return attack;
            }
            attack["input"] = "bowRelease";
            attack.update(BowCostStatus(gem, augment, snap, view->readiness, s.gem));
            const double bowPassive = passiveMult(gem && gem->IsHail() ? Core::BowSecondaryHitPacket(*gem, 1.0, augment, weaponHit) :
                gem ? Core::BowPrimaryAilmentPacket(*gem, 1.0, augment, weaponHit) : weaponHit.Split(1.0),
                { .attack = true, .projectile = true, .area = gem && gem->IsRain(), .channelling = gem && gem->snipe.has_value() });
            attack["passiveDamageMult"] = RoundHundredth(bowPassive);
            attack["hitDamageMult"] = RoundHundredth((gem ? gem->DamageAtEngineSpeed() : 1.0) * weaponDamage *
                Core::BowSupportScale(augment, false, false) * bowPassive *
                (gem && gem->IsRain() ? augment.areaDamageMult : 1.0) *
                (snap && gem && gem->snipe ? Core::SnipeChannelSpeedRatio(augment, *snap) : 1.0));
            attack["additionalProjectiles"] = augment.additionalProjectiles;
            attack["pierceCount"] = augment.pierceCount + (gem && gem->fragments ? gem->fragments->pierce : 0u);
            attack["fragments"] = gem && gem->fragments ? gem->count + augment.additionalProjectiles : 0u;
            attack["forkEnabled"] = augment.forkEnabled;
            attack["chainCount"] = augment.chainCount;
            attack["afterChainDamageMult"] = augment.afterChainDamageMult;
            attack["beamChain"] = gem && gem->arrowCannotChain;
            attack["critChanceMult"] = RoundHundredth(augment.critChanceMult);
            attack["critBonusMult"] = RoundHundredth(augment.critBonusMult);
            return attack;
        }

        // 보조 젬을 이 칸의 빈 소켓에 끼웠을 때 지금(card)과 달라지는 수치(next)와, 끼워도 효과가 없는 사유(note),
        // 효과의 일부만 적용되는 사유(partNote)(결정 557). 칸 표시와 같은 계산을 쓰므로, 끼운 뒤 칸에 나오는 값과 같다.
        json SocketPreviewJson(RE::PlayerCharacter* player, const PersistentState& state, std::size_t index,
            const Core::GemInstance& support, const json& card, const Core::StatSnapshot* snap)
        {
            auto slot = state.slots[index];
            if (!slot.HasFreeSocket() || !g_dataPack || !g_config) return json::object();
            slot.gem.socketedGems.push_back(support);
            const char* key = "computed";
            json next, preview = json::object();
            bool cannotCrit = false, sizeIgnored = false;
            const auto noteUnused = [&](const std::vector<Core::NativeSupportEvalRow>& rows) {
                if (!rows.empty() && !rows.back().applied) preview["note"] = rows.back().reason;
            };
            if (card.contains("nativeAttack")) {
                key = "nativeAttack";
                const auto augment = AttackAugment(slot, snap);
                noteUnused(augment.supportRows);
                next = NativeAttackStatsJson(player, slot, augment,
                    NativeAttackRuntime::DescribeAttackSlot(state, index, snap), snap);
            } else if (Core::IsNativeSpellId(slot.gem.gemId)) {
                key = "nativeComputed";
                if (const auto bound = NativeSpellRuntime::FindBoundSlot(static_cast<std::uint8_t>(index))) {
                    const auto augment = Core::ComputeNativeSpellAugment(slot, bound->desc, *g_dataPack, snap,
                        g_config->enforceGemRequirements, 1);
                    noteUnused(augment.supportRows);
                    if (!preview.contains("note") && augment.manaCostFloor && support.gemId == "sup.Efficiency2")
                        preview["note"] = bound->desc.isRepeatable ? "원본 주문의 기본 매지카 비용까지만 줄어듭니다." :
                            "집중 주문은 원래 초당 매지카 비용을 냅니다.";
                    cannotCrit = augment.cannotCrit;
                    sizeIgnored = augment.areaMult != bound->aug.areaMult || augment.echoedAreaMult != bound->aug.echoedAreaMult;
                    next = NativeSpellStatsJson(bound->desc, augment, snap);
                }
            } else if (const auto stats = g_statEngine->PreviewSocket(index, support, *g_dataPack, *g_config)) {
                cannotCrit = stats->slotStats[index].cannotCrit;
                next = SerializeComputedStats(stats->slotStats[index], *stats);
            }
            const auto* def = g_dataPack->FindGem(support.gemId, 1);
            const auto* level = def ? def->GetLevel(support.level) : nullptr;
            if (cannotCrit && level && Core::SummarizeGen1SupportEffect(*level).critChanceMorePct != 0.0) {
                preview["note"] = "이 스킬은 치명타가 나지 않습니다.";
            }
            const auto now = card.find(key);
            if (now == card.end()) return preview;
            json changed = json::object();
            for (const auto& [name, value] : next.items()) {
                if (const auto it = now->find(name); it == now->end() || *it != value) changed[name] = value;
            }
            // 원본 주문의 폭발 크기는 바꿀 수 없다(결정 297). 크기 말고 좋아지는 것이 없으면 비용만 느는 보조다.
            if (sizeIgnored && !preview.contains("note")) {
                bool helps = false;
                for (const auto& [name, value] : changed.items()) {
                    helps = helps || (name != "areaMult" && name != "areaSizeIgnored" && name != "manaCostMult" && name != "manaCostFloor");
                }
                preview[helps ? "partNote" : "note"] = "범위 크기는 원본 주문에 적용되지 않습니다.";
            }
            preview["next"] = std::move(changed);
            return preview;
        }

        std::string BuildPanelPayloadJson()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !g_statEngine || !g_config) {
                return "{}";
            }

            // 판이 다른 UI의 상태 응답을 만들 때는 기존 스냅샷을 읽는다.
            if (!g_uiBuildMismatch) {
                // 계약(C-1·C-34): 주 갱신 스레드, g_txMutex 미보유 상태에서만 호출한다.
                // 줍기 예약이 실행되지 못한 바닥 스탬프 젬·아이템을 목록/장비 구성 직전에 보완 연결한다.
                (void)GemInventory::RelinkPickedUpGems(player);
                (void)ItemTracker::RelinkPickedUpItems(player);

                // 장비 탭·능력치에 최신 착용 장비 및 제작 변경이 즉시 반영되도록 더티 상태를 플러시하고 스탯을 재계산한다(검수 C3).
                EquipmentSync::FlushIfDirty();
                if (!MapDeviceRuntime::IsUninstallCleanupArmed() && g_dataPack && g_dataPack->IsLoaded()) {
                    (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                }
            }

            const auto state = SaveLoad::GetStateCopy();
            const auto snap = g_statEngine->GetSnapshot();
            const auto inv = GemInventory::ListPlayerGems(player);
            const auto es = g_esPool ? g_esPool->Snapshot() : Core::EnergyShieldState{};
            const auto currencyCounts = CraftingRuntime::CountAllCurrencies(player);

            const bool treeLoaded = g_treeData && g_treeData->IsLoaded();
            const std::int32_t availNormal = treeLoaded
                ? Core::PassiveTree::ComputeAvailableNormalPoints(
                      *g_treeData, state.tree, state.exileLevel, *g_config, state.atlas.completedTierMask)
                : static_cast<std::int32_t>(state.unallocatedPassivePoints);
            const std::int32_t spentNormal = treeLoaded
                ? Core::PassiveTree::ComputeSpentNormalPoints(*g_treeData, state.tree)
                : 0;
            const std::int32_t grantedPts = treeLoaded
                ? Core::PassiveTree::ComputeGrantedPassivePoints(*g_treeData, state.tree)
                : 0;
            const std::int32_t earnedAsc = Core::PassiveTree::ComputeEarnedAscendancyPoints(state.tree, *g_config);
            const std::int32_t spentAsc = treeLoaded
                ? Core::PassiveTree::ComputeSpentAscendancyPoints(*g_treeData, state.tree)
                : 0;
            const std::int32_t availAsc = earnedAsc - spentAsc;

            json root;
            root["activeTab"] = std::string(TabNameFromId(g_activeTab.load(std::memory_order_acquire)));
            root["uiBuildMismatch"] = g_uiBuildMismatch;
            root["earlyPassiveRefund"] = Core::PassiveTree::HasEarlyRefund(state.tree.generation, state.exileLevel);
            root["freePassiveRefund"] = g_config->freePassiveRefund;
            // 7단계 G1(결정 239·248·249): 설치 패키지 세대로 꺼진 기능. UI는 이 값으로 빈 상태와 버튼을 정한다.
            {
                const auto features = Core::ActiveContentFeatures();
                root["contentGeneration"] = Core::ActiveContentGeneration();
                // 젬 규칙(소켓, 메타 젬, 미가공 젬)은 불러온 세계의 젬 세대를 따른다.
                root["gemGeneration"] = SaveLoad::WorldGemGeneration();
                const auto user = UserSettingsStore::Get();
                root["uiScale"] = { { "auto", user->autoScale }, { "multiplier", user->scaleMultiplier } };
                // 결정 311: 패널이 열린 동안(UI 모드) Magelight가 게임의 키보드 읽기를 막으므로 탭 단축키는 페이지가 받는다.
                // DirectInput 스캔 코드 그대로 보내고, 페이지가 KeyboardEvent.code로 바꿔 맞춘다.
                root["panelKeys"] = json::object();
                for (std::size_t i = 0; i < Core::kPanelActionCount; ++i) {
                    root["panelKeys"][std::string(Core::PanelActions()[i].id)] = user->keys[i];
                }
                root["hudLayout"] = HudLayoutPayload();
                root["settingsMenuInstalled"] = SettingsMenu::IsInstalled();
                root["enforceGemRequirements"] = g_config->enforceGemRequirements;
                root["contentFeatures"] = {
                    { "crafting", features.crafting }, { "mapEntry", features.mapEntry },
                    { "jewelSocketing", features.jewelSocketing }, { "charms", features.charms },
                    { "itemDrops", features.itemDrops },
                    { "identification", features.identification }, { "equipmentStats", features.equipmentStats },
                    { "virtualSlots", features.virtualSlots }, { "contentGeneration", Core::ActiveContentGeneration() },
                };
            }
            root["exileLevel"] = state.exileLevel;
            root["exileXp"] = state.exileXp;
            root["exileReqXp"] = Core::KillTracker::RequiredXpForNextExileLevel(state.exileLevel, *g_config);
            root["unallocatedPoints"] = availNormal;
            root["className"] = state.tree.classSelected
                ? DisplayClassName(state.className)
                : std::string("미선택");

            json treeJ;
            treeJ["loaded"] = treeLoaded;
            treeJ["generation"] = state.tree.generation;
            treeJ["classSelected"] = state.tree.classSelected;
            treeJ["classId"] = state.tree.classId;
            treeJ["classContentId"] = state.tree.classContentId;
            treeJ["ascendancyId"] = state.tree.ascendancyId;
            treeJ["allocatedNodes"] = state.tree.allocatedNodes;
            json attributeSelections = json::object();
            for (const auto& [nodeId, optionId] : state.tree.attributeSelections) {
                attributeSelections[std::to_string(nodeId)] = optionId;
            }
            treeJ["attributeSelections"] = std::move(attributeSelections);
            json choiceSelections = json::object();
            for (const auto& [nodeId, effectId] : state.tree.choiceSelections) {
                choiceSelections[std::to_string(nodeId)] = effectId;
            }
            treeJ["choiceSelections"] = std::move(choiceSelections);
            json mSel = json::object();
            for (const auto& [mNode, mEff] : state.tree.masterySelections) {
                mSel[std::to_string(mNode)] = mEff;
            }
            treeJ["masterySelections"] = std::move(mSel);
            treeJ["availableNormalPoints"] = availNormal;
            treeJ["spentNormalPoints"] = spentNormal;
            treeJ["grantedPassivePoints"] = grantedPts;
            treeJ["earnedAscendancyPoints"] = earnedAsc;
            treeJ["spentAscendancyPoints"] = spentAsc;
            treeJ["availableAscendancyPoints"] = availAsc;
            treeJ["bossKillCount"] = state.tree.bossKillCount;
            treeJ["dragonKillCount"] = state.tree.dragonKillCount;
            treeJ["ascendancyMilestonesBitmask"] = state.tree.ascendancyMilestonesBitmask;
            const auto* rulesPack = Core::GetRulesPack();
            const auto* rules = rulesPack ? rulesPack->Values() : nullptr;
            if (rules) {
                treeJ["spiritMilestoneRewards"] = Core::SpiritMilestoneRewards(*rules, g_config);
            }
            treeJ["atlasTierPoints"] = Core::MapSystem::CountAtlasTierPoints(state.atlas.completedTierMask);
            treeJ["milestonePassivePoints"] = Core::MapSystem::CountMilestonePassivePoints(state.tree.ascendancyMilestonesBitmask);
            treeJ["regretOrbCount"] = currencyCounts[static_cast<std::size_t>(Core::CurrencyKind::Regret)];
            treeJ["ascendancyRefundCost"] = g_config->freePassiveRefund ? 0u : g_config->ascendancyRefundCost;
            treeJ["refundAllCost"] = treeLoaded
                ? Core::PassiveTree::GetRefundAllCost(*g_treeData, state.tree, false, state.exileLevel, *g_config)
                : 0u;
            treeJ["refundAscCost"] = treeLoaded
                ? Core::PassiveTree::GetRefundAllCost(*g_treeData, state.tree, true, state.exileLevel, *g_config)
                : 0u;
            // 재검수 R-7: 노드 하나를 회수할 때의 실제 비용(자동 회수되는 마스터리 포함)을 C++ 계산 그대로 보낸다.
            // JS가 따로 근사하면 마스터리가 딸린 주요 패시브(1 + 자동 회수 수)와 AscendancyRefundCost=0일 때 어긋났다.
            json refundNodeCosts = json::object();
            if (treeLoaded) {
                for (const auto nid : state.tree.allocatedNodes) {
                    auto dependents = Core::PassiveTree::RefundDependents(*g_treeData, state.tree, nid);
                    if (dependents.empty()) {
                        refundNodeCosts[std::to_string(nid)] =
                            Core::PassiveTree::GetRefundNodeCost(*g_treeData, state.tree, nid, state.exileLevel, *g_config);
                    } else {
                        refundNodeCosts[std::to_string(nid)] = { { "blockedBy", std::move(dependents) } };
                    }
                }
                for (const auto& [mNode, mEff] : state.tree.masterySelections) {
                    refundNodeCosts[std::to_string(mNode)] =
                        Core::PassiveTree::GetRefundNodeCost(*g_treeData, state.tree, mNode, state.exileLevel, *g_config);
                }
            }
            treeJ["refundNodeCosts"] = std::move(refundNodeCosts);
            // 이미 효과를 고른 마스터리에서 다른 효과로 바꿀 때의 비용(SelectMastery가 실제로 쓰는 함수로 계산)
            json masterySwapCosts = json::object();
            for (const auto& [mNode, mEff] : state.tree.masterySelections) {
                const std::uint32_t otherEffect = (mEff == 0u) ? 1u : 0u;  // 현재와 다른 아무 효과
                masterySwapCosts[std::to_string(mNode)] =
                    Core::PassiveTree::GetSelectMasterySwapCost(state.tree, mNode, otherEffect, *g_config);
            }
            treeJ["masterySwapCosts"] = std::move(masterySwapCosts);

            // 5단계(결정 164): 패시브 주얼 소켓 장착 현황 직렬화
            json sockJewelsJ = json::object();
            if (g_itemData && g_itemData->IsLoaded()) {
                for (const auto& [nid, jRec] : state.socketedJewels) {
                    const auto* baseForm = RE::TESForm::LookupByID<RE::TESBoundObject>(jRec.baseFormId);
                    const std::string baseName = (baseForm && baseForm->GetName()) ? baseForm->GetName() : "주얼";
                    const Core::EquippedSlotInput dummy{};
                    const auto card = Core::ItemFormatter::FormatItem(
                        &jRec, baseName, Core::EquipSlot::Belt, dummy, true, *g_itemData);
                    sockJewelsJ[std::to_string(nid)] = json{
                        { "nodeId", nid },
                        { "baseFormId", jRec.baseFormId },
                        { "jewelColor", jRec.jewelColor },
                        { "rarity", RarityStr(jRec.rarity) },
                        { "title", card.title },
                        { "card", SerializeFormattedCard(card) }
                    };
                }
            }
            if (g_gen1Items) {
                for (const auto& [nodeId, item] : state.gen1SocketedJewels) {
                    const auto* base = g_gen1Items->FindBase(item.baseId);
                    auto card = Core::BuildGen1EquipmentPayload(*g_gen1Items, item);
                    if (!base || !card) {
                        sockJewelsJ[std::to_string(nodeId)] = { { "nodeId", nodeId }, { "incompatible", true },
                            { "title", kIncompatibleJewel }, { "baseId", item.baseId } };
                        continue;
                    }
                    const auto hasTag = [&](std::string_view tag) { return std::ranges::find(base->tags, tag) != base->tags.end(); };
                    sockJewelsJ[std::to_string(nodeId)] = {
                        { "nodeId", nodeId }, { "title", (*card)["name"] }, { "rarity", (*card)["rarity"] },
                        { "jewelColor", hasTag("strjewel") ? 0 : hasTag("dexjewel") ? 1 : 2 },
                        { "card", { { "affixLines", (*card)["affixes"] } } }
                    };
                }
            }
            treeJ["socketedJewels"] = std::move(sockJewelsJ);
            root["tree"] = std::move(treeJ);

            const auto guardSnap = g_skillSystem ? g_skillSystem->GuardSnapshot() : Core::GuardShieldSnapshot{};
            const auto hhStacks = MonsterRuntime::ActiveHeadhunterStackCount();

            if (snap) {
                json st;
                st["str"] = snap->str;
                st["dex"] = snap->dex;
                st["intel"] = snap->intel;
                st["poeMaxLife"] = std::round(snap->poeMaxLife);
                if (snap->passiveAilments.HasAbundance()) {
                    if (auto* pc = RE::PlayerCharacter::GetSingleton()) {
                        const double maximum = pc->GetActorValueMax(RE::ActorValue::kHealth);
                        if (maximum > 0) st["poeOverflowLife"] = std::round(
                            PassiveRuntime::OverflowLife(*snap, pc) * snap->poeMaxLife / maximum);
                    }
                }
                st["poeMaxMana"] = std::round(snap->poeMaxMana);
                if (snap->poe2Passives) {
                    st["stunThreshold"] = std::round(snap->stunThreshold);
                    st["physicalThorns"] = std::round(snap->physicalThorns);
                    if (const auto breach = Core::ChayulaRules::FromSnapshot(*snap); breach && breach->enabled) {
                        st["flameChaos"] = snap->flameChaosPct;
                        st["purpleFlames"] = snap->flameStacks;
                    }
                    if (Core::RunicWardRules::FromSnapshot(*snap)) {
                        st["ward"] = std::round(RunicWardRuntime::Amount());
                        st["maxWard"] = std::round(snap->maxRunicWard);
                        st["leylineMore"] = RunicWardRuntime::DamageMorePct(CombatHooks::CombatGeneration());
                    }
                    if (snap->rageParameters.maximum > 0) {
                        st["rage"] = snap->rage;
                        st["maxRage"] = snap->rageParameters.maximum;
                    }
                    const auto& weapon = snap->weaponLocal[static_cast<std::size_t>(Core::AttackHand::Main)];
                    st["attackLeech"] = { snap->passiveAilments.attackLifeLeechPct + weapon.lifeLeechPct,
                        snap->passiveAilments.attackManaLeechPct + weapon.manaLeechPct };
                    st["lifePerHit"] = snap->passiveAilments.lifePerAttackHit + weapon.lifePerHit;
                    st["charges"] = snap->charges;
                    st["maxCharges"] = snap->chargeRules.maximum;
                }
                // 생명력·마나와 같은 PoE 단위로 보낸다. 풀의 최대치는 창이 게임을 멈춘 동안 갱신되지 않아 스냅샷에서 읽는다.
                const double baseHealth = std::max(1.0,
                    static_cast<double>(player->AsActorValueOwner()->GetPermanentActorValue(RE::ActorValue::kHealth)) -
                        state.appliedHealthDelta);
                st["esCurrent"] = std::round(Core::ComputePoeEnergyShield(
                    es.current, baseHealth, snap->poeMaxEnergyShield, snap->expectedPoeLife));
                st["esMax"] = std::round(snap->poeMaxEnergyShield);
                st["armour"] = std::round(snap->armour);
                st["evasion"] = std::round(AilmentRuntime::PlayerEvasion(*snap));
                st["deflectionRating"] = std::round(snap->deflectionRating);
                st["penetrationPct"] = {
                    { "fire", snap->penetrationPct[static_cast<std::size_t>(Core::DamageType::Fire)] },
                    { "cold", snap->penetrationPct[static_cast<std::size_t>(Core::DamageType::Cold)] },
                    { "lightning", snap->penetrationPct[static_cast<std::size_t>(Core::DamageType::Lightning)] },
                    { "chaos", snap->penetrationPct[static_cast<std::size_t>(Core::DamageType::Chaos)] },
                };
                st["attackElementalPenetrationPct"] = snap->attackElementalPenetrationPct;
                st["fireResist"] = std::round(snap->fireResist);
                st["coldResist"] = std::round(snap->coldResist);
                st["lightningResist"] = std::round(snap->lightningResist);
                st["chaosResist"] = std::round(snap->chaosResist);
                // 계산 전 스냅숏의 최대 저항은 NaN이다(StatEngine.h). 화면에는 규칙의 기본 최대값을 보인다.
                const double baseMaxResist = Core::ActiveRuleValues().resistance.baseMaxPercent;
                const auto maxResistOrBase = [baseMaxResist](double v) {
                    return std::round(std::isfinite(v) ? v : baseMaxResist);
                };
                st["maxFireResist"] = maxResistOrBase(snap->maxFireResist);
                st["maxColdResist"] = maxResistOrBase(snap->maxColdResist);
                st["maxLightningResist"] = maxResistOrBase(snap->maxLightningResist);
                st["maxChaosResist"] = maxResistOrBase(snap->maxChaosResist);
                st["physDR"] = std::round(snap->physDamageReduction);
                st["elemDR"] = std::round(snap->elementalDamageReduction);
                st["attackBlock"] = std::round(snap->attackBlockChance);
                st["spellBlock"] = std::round(snap->spellBlockChance);
                st["spellSuppression"] = std::round(snap->spellSuppressionChance);
                st["spellDodge"] = std::round(snap->spellDodgeChance);
                st["momRatio"] = std::round(snap->momRatio * 100.0);
                st["lifeRegenPerSec"] = std::round(snap->lifeRegenPerSec * 10.0) / 10.0;
                st["incManaRegenPct"] = std::round(snap->incManaRegenPct);
                st["incMovementSpeedPct"] = std::round(snap->incMovementSpeedPct);
                st["movementSpeedApplied"] = snap->poe2Passives;
                st["bloodMagic"] = snap->bloodMagic;
                st["chaosInoculation"] = snap->chaosInoculation;
                st["resoluteTechnique"] = snap->resoluteTechnique;
                st["unwaveringStance"] = snap->unwaveringStance;
                st["spiritReserved"] = snap->reservedSpirit;
                if (snap->totemReservedSpirit) st["totemReservedSpirit"] = snap->totemReservedSpirit;
                st["spiritMax"] = snap->maxSpirit;
                st["guardShield"] = guardSnap.active ? std::round(guardSnap.currentShieldSkyrim) : 0.0;
                st["guardMax"] = guardSnap.active ? std::round(guardSnap.maxShieldSkyrim) : 0.0;
                st["hhStacks"] = hhStacks;
                root["stats"] = std::move(st);
                if (g_treeData && g_treeData->UsesChoiceRules()) {
                    if (TotemRuntime::Available(*snap)) {
                        const auto& p = snap->passiveAilments.totems;
                        root["totem"] = { { "selection", TotemRuntime::Selection() },
                            { "bond", p.Bond() }, { "manual", p.manual }, { "embankments", p.embankments },
                            { "range", p.PlacementRange() }, { "duration", p.Duration() } };
                    }
                    auto& grants = root["grantedSkills"] = json::array();
                    for (const auto& skill : snap->grantedSkills) {
                        auto costs = json::array();
                        for (const auto& cost : skill.costs) {
                            costs.push_back({ { "resource", cost.resource }, { "amount", cost.amount },
                                { "perSecond", cost.perSecond }, { "percent", cost.percent } });
                        }
                        auto sources = json::array();
                        for (const auto& src : skill.sources) {
                            sources.push_back({ { "nodeId", src.nodeId }, { "effectId", src.effectId } });
                        }
                        grants.push_back({ { "id", skill.id }, { "name", skill.name }, { "description", skill.description },
                            { "activation", skill.activation }, { "level", skill.level }, { "sockets", skill.sockets },
                            { "cooldownMs", skill.cooldownMs }, { "storedUses", skill.storedUses },
                            { "reservation", skill.reservation }, { "costs", std::move(costs) },
                            { "sources", std::move(sources) }, { "ready", skill.Ready() },
                            { "enabled", skill.enabled }, { "reason", skill.reason } });
                    }
                }
            }

            json slotsArr = json::array();
            const auto metaViews = MetaRuntime::GetSlotViews();
            const auto buffViews = BuffRuntime::GetBuffViews();
            const auto skillBuffs = SkillBuffRuntime::GetView();
            const auto triggerCounts = NativeAttackRuntime::GetTriggerCounts();
            const auto bowBag = BowBag(inv);
            for (std::size_t i = 0; i < state.slots.size(); ++i) {
                const auto& s = state.slots[i];
                const std::uint16_t bit = static_cast<std::uint16_t>(1u << i);
                json sj;
                sj["slotIndex"] = i;
                sj["occupied"] = s.occupied;
                sj["linkedAttackSlot"] = s.linkedAttackSlot;
                sj["auraRequested"] = (state.activeAuraMask & bit) != 0;
                sj["auraActive"] = snap && ((snap->effectiveActiveAuraMask & bit) != 0);
                if (s.occupied) {
                    const auto& id = s.gem.gemId;
                    if (id == "gem.HeraldOfIce" || id == "gem.HeraldOfAsh" || id == "gem.HeraldOfThunder") {
                        sj["triggerCount"] = id == "gem.HeraldOfIce" ? triggerCounts.ice
                            : id == "gem.HeraldOfAsh" ? triggerCounts.ash : triggerCounts.thunder;
                    } else if (id == "gem.HeraldOfPlague") {
                        sj["triggerCount"] = triggerCounts.plague;
                    }
                }
                // 포효 키 조합에 둘 수 있는 젬과 지금 둔 자리(결정 595)
                if (SaveLoad::WorldGemGeneration() == 1 && s.occupied &&
                    Core::SaveRecord::CanAssignGemToInput(Core::SkillInputSlot::ComboLeft, s.gem.gemId, g_dataPack)) {
                    const auto on = [&](Core::SkillInputSlot input) { return state.inputAssignments[static_cast<std::size_t>(input)] == i; };
                    sj["combo"] = on(Core::SkillInputSlot::ComboLeft) ? "comboLeft" : on(Core::SkillInputSlot::ComboRight) ? "comboRight" : "";
                }
                sj["auraWeaponUnmet"] = snap && ((snap->weaponBlockedAuraMask & bit) != 0);
                if (s.occupied) {
                    const auto worldGeneration = SaveLoad::WorldGemGeneration();
                    if (worldGeneration >= 1 && Core::IsNativeSpellId(s.gem.gemId)) {
                        sj["reservable"] = false;
                        sj["gem"] = SerializeGemInstance(s.gem, snap.get(), 0, static_cast<std::uint8_t>(i));
                        if (const auto bound = NativeSpellRuntime::FindBoundSlot(static_cast<std::uint8_t>(i))) {
                            sj["nativeComputed"] = NativeSpellStatsJson(bound->desc, bound->aug, snap.get());
                        }
                    } else if (worldGeneration == 1 && (Core::IsNativeAttackId(s.gem.gemId) ||
                        Core::SaveRecord::CanAssignGemToInput(Core::SkillInputSlot::BowRelease, s.gem.gemId))) {
                        sj["reservable"] = false;
                        sj["gem"] = SerializeGemInstance(s.gem, snap.get(), 0, static_cast<std::uint8_t>(i));
                        const auto augment = AttackAugment(s, snap.get());
                        auto& children = sj["gem"]["socketedGems"];
                        for (const auto& row : augment.supportRows) {
                            children[row.socketIndex]["hasTarget"] = row.applied;
                            children[row.socketIndex]["statusReason"] = row.reason;
                        }
                        const auto view = NativeAttackRuntime::DescribeAttackSlot(state, i, snap.get());
                        auto attack = NativeAttackStatsJson(player, s, augment, view, snap.get());
                        attack["aftershockCount"] = triggerCounts.aftershock;
                        attack["ancestralCount"] = triggerCounts.ancestral;
                        if (view) {
                            if (g_queue && Core::ParseAttackBindingId(s.gem.gemId) == Core::NativeAttackKind::BowShot) {
                                const auto menu = Core::CompareBowSupports(s, bowBag, *g_dataPack,
                                    g_config->enforceGemRequirements ? snap.get() : nullptr, g_queue->CurrentGeneration());
                                if (!menu.revision.empty()) {
                                    attack["comparison"] = BowMenuJson(menu);
                                    attack["lastShot"] = BowReportJson(BowCombatRuntime::LatestReport(s.gem.instanceId));
                                }
                            }
                            attack["resolved"] = view->resolved;
                            attack["assigned"] = view->assigned;
                            attack["sneakSnipe"] = view->sneakSnipe;
                            attack["weaponMismatch"] = view->weaponMismatch;
                            attack["cycloneFirst"] = view->cycloneFirst;
                            attack["resolvedSlot"] = view->resolvedSlot;
                            attack["candidates"] = view->candidates;
                        }
                        sj["nativeAttack"] = std::move(attack);
                        (void)AttachSlotRuntime(sj, s, worldGeneration, metaViews[i], buffViews[i],
                            snap.get(), i, skillBuffs, &augment);
                    } else {
                        // 켜기 버튼: 세대 1은 예약 유형(HasReservation, 결정 272), 세대 0은 오라·전령. ToggleAuraSlot과 같은 기준.
                        const auto* def = g_dataPack ? g_dataPack->FindGem(s.gem.gemId, worldGeneration) : nullptr;
                        sj["reservable"] = def != nullptr && (worldGeneration >= 1
                            ? def->skillTypes.contains("HasReservation")
                            : (def->kind == Core::GemKind::Aura || def->kind == Core::GemKind::Herald));
                        // 켰을 때의 정신력. 켜기 명령(ToggleAuraSlot)과 같은 판정을 쓴다.
                        if (sj["reservable"] == true && sj["auraRequested"] == false) {
                            const auto on = g_statEngine->PreviewSpiritToggle(i, static_cast<std::uint16_t>(state.activeAuraMask | bit),
                                *g_dataPack, *g_config);
                            if (on.canReserve) sj["ifOn"] = { { "missingLinkedSkill", on.missingLinkedSkill }, { "weaponBlocked", on.weaponBlocked },
                                { "requested", on.requestedSpirit }, { "reserved", on.reservedSpirit },
                                { "blocked", g_config->enforceGemRequirements && !on.meetsRequirements ? "요구치가 모자라 켤 수 없습니다."
                                    : on.missingLinkedSkill ? (s.gem.gemId == "gem.Blasphemy" ?
                                        "요구치를 충족한 저주 스킬 젬을 하나 끼우세요." : "요구치를 충족한 원거리 공격 젬을 하나 끼우세요.")
                                    : on.weaponBlocked ? "맞는 무기를 들어야 켤 수 있습니다." : "" } };
                        }
                        // P3-7: 대리 파워(포효 키)를 쓰는 칸. 철의 수호는 예약 버프이면서 파워라 켜기와 함께 보인다.
                        sj["powerSlot"] = def != nullptr && ProxySpellRuntime::UsesPowerProxy(*def, worldGeneration);
                        sj["gem"] = SerializeGemInstance(s.gem, snap.get(), 0, static_cast<std::uint8_t>(i));
                        // Sword gems use their full computed cost and damage. Only their input competes with native attacks.
                        if (worldGeneration == 1 && (s.gem.gemId == Core::SwordSkills::kEngage ||
                                s.gem.gemId == Core::SwordSkills::kEviscerate)) {
                            if (const auto view = NativeAttackRuntime::DescribeAttackSlot(state, i, snap.get())) {
                                sj["nativeAttack"] = {
                                    { "sword", true },
                                    { "input", view->input == Core::SkillInputSlot::PowerAttack ? "powerAttack" : "normalAttack" },
                                    { "resolved", view->resolved }, { "assigned", view->assigned },
                                    { "weaponMismatch", view->weaponMismatch }, { "cycloneFirst", view->cycloneFirst },
                                    { "resolvedSlot", view->resolvedSlot }, { "candidates", view->candidates }
                                };
                            }
                        }
                        (void)AttachSlotRuntime(sj, s, worldGeneration, metaViews[i], buffViews[i],
                            snap.get(), i, skillBuffs);
                        if (snap && snap->slotStats[i].gemId == s.gem.gemId) {
                            const auto& computed = snap->slotStats[i];
                            sj["computed"] = SerializeComputedStats(computed, *snap);
                            if (computed.gloryCost > 0.0 && s.gem.instanceId == computed.gemInstanceId) {
                                WriteGlory(sj["computed"], computed, *snap);
                            }
                        }
                    }
                }
                slotsArr.push_back(std::move(sj));
            }
            root["slots"] = std::move(slotsArr);

            const auto gemGeneration = SaveLoad::WorldGemGeneration();
            // P4b-4 R1: 선택 창의 '원본 공격'. 연결된 칸을 함께 보인다(같은 공격을 여러 칸에 연결할 수 있음).
            if (gemGeneration == 1) {
                json attacks = json::array();
                for (const std::string_view bindingId : { "attack:MeleeStrike", "attack:MeleeSlam", "attack:Bow" }) {
                    json bound = json::array();
                    for (std::size_t i = 0; i < state.slots.size(); ++i) {
                        if (state.slots[i].occupied && state.slots[i].gem.gemId == bindingId) {
                            bound.push_back(i);
                        }
                    }
                    attacks.push_back(json{ { "bindingId", bindingId }, { "name", NativeAttackNameKo(bindingId) },
                        { "description", NativeAttackHelpKo(bindingId) },
                        { "boundSlots", std::move(bound) } });
                }
                root["nativeAttacks"] = std::move(attacks);
            }
            // 결정 308: 세대 1 보조 젬마다 칸별로 꽂을 수 있는지와 사유(선택 창의 '넣을 수 없음 + 사유').
            // 거래(SocketSubGem)와 같은 판정 함수를 쓰고, 남은 소켓 수는 보지 않는다(빈 소켓을 눌러 선택 창이 열림).
            std::array<std::optional<std::unordered_set<std::string>>, Core::kSkillSlotCount> slotNativeTypes;
            const auto metaChildTypes = gemGeneration >= 1 ? NativeMetaChildTypesLookup() : Core::NativeSpellTypesLookup{};
            if (gemGeneration >= 1) {
                for (std::size_t i = 0; i < state.slots.size(); ++i) {
                    if (state.slots[i].occupied && Core::IsNativeSpellId(state.slots[i].gem.gemId)) {
                        if (const auto desc = NativeSpellRuntime::DescribeBindingId(state.slots[i].gem.gemId)) {
                            slotNativeTypes[i] = Core::InferNativeSpellSkillTypes(*desc);
                        }
                    }
                }
            }
            // 꽂을 수 있는 칸에는 끼운 뒤 달라질 수치(next)도 싣는다. 같은 젬이 여러 묶음이면 한 번만 계산한다.
            std::map<std::tuple<std::string, std::uint8_t, std::uint8_t, bool>, json> checksByGem;
            const auto supportSlotChecks = [&](const Core::GemInstance& support) {
                const auto& gemId = support.gemId;
                const bool nested = !support.socketedGems.empty();
                auto& checks = checksByGem[{ gemId, support.level, support.quality, nested }];
                if (!checks.is_null()) return checks;
                checks = json::array();
                if (!g_dataPack) return checks;
                for (std::size_t i = 0; i < state.slots.size(); ++i) {
                    if (!state.slots[i].occupied) {
                        continue;
                    }
                    const auto& parent = state.slots[i].gem.gemId;
                    const bool held = Core::GemForms::AllowedMetaSkill(parent, gemId);
                    const auto* sub = g_dataPack->FindGem(gemId, gemGeneration);
                    if (!sub || (!held && !sub->isSupport)) continue;
                    const auto& types = slotNativeTypes[i];
                    const auto check = Core::GemTransaction::EvaluateSupportForSlot(
                        state.slots[i], gemId, *g_dataPack, gemGeneration, false, {},
                        types ? &*types : nullptr, metaChildTypes);
                    json entry{ { "slot", i }, { "ok", check.ok }, { "reason", check.reason } };
                    if (held) {
                        entry["heldSkill"] = true;
                        if (nested) {
                            entry["ok"] = false;
                            entry["reason"] = "담을 스킬 젬의 보조를 먼저 빼세요.";
                        }
                    } else if (check.ok) {
                        entry.update(SocketPreviewJson(player, state, i, support, root["slots"][i], snap.get()));
                    }
                    checks.push_back(std::move(entry));
                }
                return checks;
            };
            json invArr = json::array();
            for (const auto& t : inv.trackedGems) {
                json tj;
                tj["tracked"] = true;
                tj["ownerFormId"] = t.key.ownerFormId;
                tj["uniqueId"] = t.key.uniqueId;
                tj["gemId"] = t.gem.gemId;
                tj["name"] = DisplayGemName(t.gem.gemId);
                AddGemHelp(tj, t.gem, snap.get());
                tj["reason"] = Core::GemForms::UseReasonText(
                    Core::GemForms::ClassifyUse(gemGeneration, t.gem.gemId).reason);
                tj["level"] = t.gem.level;
                tj["socketCount"] = t.gem.socketCount;
                tj["socketedCount"] = t.gem.socketedGems.size();
                tj["count"] = 1;
                Core::GemKind kind = Core::GemKind::Unknown;
                if (g_dataPack) {
                    if (const auto* def = g_dataPack->FindGem(t.gem.gemId, gemGeneration)) {
                        kind = def->kind;
                    }
                }
                tj["kind"] = GemKindStr(kind);
                if (gemGeneration >= 1) {
                    tj["metaBlock"] = MetaSocketBlockText(t.gem.gemId, kind, gemGeneration);
                    if (kind == Core::GemKind::Support || Core::GemForms::AllowedMetaSkill("gem.ProjectedMirage", t.gem.gemId) ||
                        Core::GemForms::AllowedMetaSkill("gem.Blasphemy", t.gem.gemId) ||
                        Core::GemForms::AllowedMetaSkill("gem.Pounce", t.gem.gemId)) {
                        tj["slotChecks"] = supportSlotChecks(t.gem);
                    }
                }
                invArr.push_back(std::move(tj));
            }
            for (const auto& p : inv.plainStacks) {
                Core::GemKind kind = Core::GemKind::Unknown;
                if (g_dataPack) {
                    if (const auto* def = g_dataPack->FindGem(p.gemId, gemGeneration)) {
                        kind = def->kind;
                    }
                }
                json pj;
                pj["tracked"] = false;
                pj["ownerFormId"] = 0;
                pj["uniqueId"] = 0;
                pj["gemId"] = p.gemId;
                pj["name"] = DisplayGemName(p.gemId);
                pj["help"] = GemHelp(p.gemId, 1);
                if (auto effect = GemEffect(p.gemId, 1); !effect.empty()) pj["effect"] = std::move(effect);
                pj["reason"] = Core::GemForms::UseReasonText(
                    Core::GemForms::ClassifyUse(gemGeneration, p.gemId).reason);
                pj["level"] = 1;
                // 결정 270: 데이터 없는 젬을 칸에 넣으면 받는 소켓 수(세대 1은 2칸, 오라·전령·메타 포함).
                pj["socketCount"] = Core::GemTransaction::SupportsSubSockets(kind, gemGeneration)
                    ? Core::GemTransaction::DefaultStarterSockets(gemGeneration, g_config->starterSockets) : 0;
                pj["socketedCount"] = 0;
                pj["count"] = p.count;
                pj["kind"] = GemKindStr(kind);
                if (gemGeneration >= 1) {
                    pj["metaBlock"] = MetaSocketBlockText(p.gemId, kind, gemGeneration);
                    if (kind == Core::GemKind::Support || Core::GemForms::AllowedMetaSkill("gem.ProjectedMirage", p.gemId) ||
                        Core::GemForms::AllowedMetaSkill("gem.Blasphemy", p.gemId) ||
                        Core::GemForms::AllowedMetaSkill("gem.Pounce", p.gemId)) {
                        pj["slotChecks"] = supportSlotChecks(Core::GemInstance{ .gemId = p.gemId, .level = 1, .socketCount = 0 });
                    }
                }
                invArr.push_back(std::move(pj));
            }
            root["inventory"] = std::move(invArr);

            // 방향 C(결정 296): 플레이어가 배운 스카이림 원본 주문 목록 (세대 1)
            json nativeSpellsArr = json::array();
            if (gemGeneration >= 1) {
                std::unordered_map<std::string, int> boundSlotById;
                // P4b-3(결정 299·301): 메타 젬이 든 칸. 원본 주문마다 담을 수 있는지와 이미 담긴 메타 칸을 보인다.
                std::vector<std::size_t> metaSlotIndices;
                for (std::size_t i = 0; i < state.slots.size(); ++i) {
                    if (state.slots[i].occupied && Core::IsNativeSpellId(state.slots[i].gem.gemId)) {
                        boundSlotById.emplace(state.slots[i].gem.gemId, static_cast<int>(i));
                    } else if (state.slots[i].occupied && g_dataPack) {
                        const auto* def = g_dataPack->FindGem(state.slots[i].gem.gemId, gemGeneration);
                        if (def && def->kind == Core::GemKind::Trigger) {
                            metaSlotIndices.push_back(i);
                        }
                    }
                }
                const auto knownSpells = NativeSpellRuntime::EnumeratePlayerNativeSpells(player);
                if (snap && gemGeneration == 1) {
                    root["starter"] = StarterJson(player, state, *snap, inv, knownSpells);
                }
                for (const auto& sp : knownSpells) {
                    int boundSlot = -1;
                    if (const auto it = boundSlotById.find(sp.bindingId); it != boundSlotById.end()) {
                        boundSlot = it->second;
                    }
                    json metaChecks = json::array();
                    json metaSlots = json::array();
                    for (const auto i : metaSlotIndices) {
                        const auto& metaGem = state.slots[i].gem;
                        const auto check = Core::GemTransaction::EvaluateNativeSpellForMetaSlot(
                            state.slots[i], sp, *g_dataPack, gemGeneration);
                        metaChecks.push_back(json{ { "slot", i }, { "ok", check.ok }, { "reason", check.reason } });
                        if (std::ranges::any_of(metaGem.socketedGems,
                                [&sp](const Core::GemInstance& c) { return c.gemId == sp.bindingId; })) {
                            metaSlots.push_back(i);
                        }
                    }
                    nativeSpellsArr.push_back(json{
                        { "bindingId", sp.bindingId },
                        { "name", sp.displayName },
                        { "school", sp.schoolName },
                        { "tags", NativeDescriptorTagsJson(sp) },
                        { "hasDamage", sp.hasDamage },
                        { "isProjectile", sp.isProjectile },
                        { "isArea", sp.isArea },
                        { "isRepeatable", sp.isRepeatable },
                        { "boundSlot", boundSlot },
                        { "metaChecks", std::move(metaChecks) },
                        { "metaSlots", std::move(metaSlots) }
                    });
                }
            }
            root["nativeSpells"] = std::move(nativeSpellsArr);

            // 결정 268(계획 4.10): 세대 1 미가공 젬. 묶음마다 새길 젬(같은 종류 전부, 못 하면 사유)과 레벨을 올릴 대상.
            json uncutArr = json::array();
            if (gemGeneration >= 1 && g_dataPack && g_dataPack->IsLoaded()) {
                for (const auto& stack : UncutGemRuntime::ListPlayerUncutGems(player)) {
                    json uj;
                    uj["contentId"] = stack.contentId;
                    uj["name"] = stack.name;
                    uj["kind"] = UncutKindStr(stack.spec.kind);
                    uj["level"] = stack.spec.level;
                    uj["count"] = stack.count;

                    std::vector<json> engraveRows;
                    for (const auto& entry : Core::GemForms::kKnownContent) {
                        const auto* def = g_dataPack->FindGem(std::string(entry.contentId), gemGeneration);
                        if (!def) {
                            continue;
                        }
                        const auto kind = Core::ClassifyGemUncutKind(*def);
                        if (!kind || *kind != stack.spec.kind || def->craftingTier == 0) {
                            continue;
                        }
                        const auto eligibility = Core::UncutGems::CanEngraveGem(stack.spec, entry.contentId, *g_dataPack);
                        engraveRows.push_back(json{
                            { "gemId", entry.contentId },
                            { "name", DisplayGemName(std::string(entry.contentId)) },
                            { "help", Core::BuildGemHelpText(*def, def->isSupport ? std::uint8_t{ 1 } : stack.spec.level) },
                            { "tier", def->craftingTier },
                            { "ok", eligibility.ok },
                            { "reason", eligibility.message },
                        });
                    }
                    std::ranges::stable_sort(engraveRows, [](const json& a, const json& b) {
                        if (a["ok"] != b["ok"]) return a["ok"].get<bool>();
                        return a["tier"].get<int>() < b["tier"].get<int>();
                    });
                    uj["engrave"] = std::move(engraveRows);

                    json levelArr = json::array();
                    if (stack.spec.kind != Core::UncutGemKind::Support) {
                        const auto addTarget = [&](const Core::GemUpgradeTarget& target, std::string_view gemId,
                                                   std::uint8_t level, std::string where, std::uint64_t instanceId) {
                            const auto* def = g_dataPack->FindGem(std::string(gemId), gemGeneration);
                            const auto kind = def ? Core::ClassifyGemUncutKind(*def) : std::nullopt;
                            if (!kind || *kind != stack.spec.kind) {
                                return;
                            }
                            const auto eligibility = UncutGemRuntime::CanLevelUp(
                                player, state.slots, stack.spec, target, *g_dataPack);
                            levelArr.push_back(json{
                                { "target", {
                                    { "targetKind", static_cast<int>(target.kind) },
                                    { "slot", target.slotIndex },
                                    { "socketIdx", target.socketIndex },
                                    { "ownerFormId", target.itemKey.ownerFormId },
                                    { "uniqueId", target.itemKey.uniqueId },
                                    { "gemId", target.gemId },
                                    { "instanceId", instanceId },
                                } },
                                { "where", std::move(where) },
                                { "gemId", std::string(gemId) },
                                { "name", DisplayGemName(std::string(gemId)) },
                                { "level", level },
                                { "ok", eligibility.ok },
                                { "reason", eligibility.message },
                            });
                        };
                        for (std::size_t i = 0; i < state.slots.size(); ++i) {
                            const auto& s = state.slots[i];
                            if (!s.occupied) {
                                continue;
                            }
                            Core::GemUpgradeTarget slotTarget;
                            slotTarget.kind = Core::GemUpgradeTargetKind::SlottedGem;
                            slotTarget.slotIndex = static_cast<std::uint8_t>(i);
                            addTarget(slotTarget, s.gem.gemId, s.gem.level, std::format("칸 {}", i + 1), s.gem.instanceId);
                            for (std::size_t j = 0; j < s.gem.socketedGems.size(); ++j) {
                                Core::GemUpgradeTarget socketTarget;
                                socketTarget.kind = Core::GemUpgradeTargetKind::MetaSocketedGem;
                                socketTarget.slotIndex = static_cast<std::uint8_t>(i);
                                socketTarget.socketIndex = j;
                                const auto& child = s.gem.socketedGems[j];
                                addTarget(socketTarget, child.gemId, child.level, std::format("칸 {} 소켓 {}", i + 1, j + 1),
                                    child.instanceId);
                            }
                        }
                        for (const auto& t : inv.trackedGems) {
                            Core::GemUpgradeTarget bagTarget;
                            bagTarget.kind = Core::GemUpgradeTargetKind::TrackedBagGem;
                            bagTarget.itemKey = t.key;
                            addTarget(bagTarget, t.gem.gemId, t.gem.level, "가방", t.gem.instanceId);
                        }
                        for (const auto& p : inv.plainStacks) {
                            Core::GemUpgradeTarget plainTarget;
                            plainTarget.kind = Core::GemUpgradeTargetKind::PlainBagGem;
                            plainTarget.gemId = p.gemId;
                            // 데이터 없는 젬 묶음은 그중 하나만 추적 젬으로 바뀐다(계획 4.3).
                            addTarget(plainTarget, p.gemId, 1,
                                p.count > 1 ? std::format("가방(×{} 중 1개)", p.count) : std::string("가방"), 0);
                        }
                    }
                    uj["levelUp"] = std::move(levelArr);
                    uncutArr.push_back(std::move(uj));
                }
            }
            root["uncutGems"] = std::move(uncutArr);

            // 4단계 3번째 탭(장비·제작) 페이로드(결정 156, 157, 158, 160)
            // The existing gear payload is consumed by the legacy crafting UI.
            const bool itemsLoaded = g_itemData && g_itemData->HasItemContent() && Core::ActiveContentFeatures().crafting;
            json gearJ;
            gearJ["loaded"] = itemsLoaded;
            gearJ["engineRing2"] = GridProvider::UsesEngineRings();
            if (itemsLoaded) {
                json curArr = json::array();
                for (std::size_t i = 0; i < Core::kCurrencyKindCount; ++i) {
                    const auto kind = static_cast<Core::CurrencyKind>(i);
                    const auto* def = g_itemData->FindCurrency(kind);
                    curArr.push_back(json{
                        { "kind", i },
                        { "id", def ? def->id : std::string("Currency") },
                        { "koName", def ? def->koName : std::string("오브") },
                        { "koDesc", def ? def->koDesc : std::string() },
                        { "count", currencyCounts[i] }
                    });
                }
                gearJ["currencies"] = std::move(curArr);

                const auto tokens = CraftingRuntime::ListPlayerTokens(player);
                json tokArr = json::array();
                for (const auto& tk : tokens) {
                    tokArr.push_back(json{
                        { "tier", tk.tier },
                        { "rarity", RarityStr(tk.rarity) },
                        { "rarityCode", static_cast<std::uint8_t>(tk.rarity) },
                        { "slotGroup", static_cast<std::uint8_t>(tk.slotGroup) },
                        { "slotLabel", tk.isUniqueToken ? "고유" : TokenSlotGroupLabelKo(tk.slotGroup) },
                        { "isUniqueToken", tk.isUniqueToken },
                        { "count", tk.count },
                        { "displayName", tk.displayName }
                    });
                }
                gearJ["tokens"] = std::move(tokArr);

                const auto gearInputs = EquipmentSync::GetCurrentGearSnapshot();
                const auto gearMetas = EquipmentSync::GetCurrentGearMeta();
                json eqArr = json::array();
                for (std::size_t i = 0; i < Core::kEquipSlotCount; ++i) {
                    const auto slot = static_cast<Core::EquipSlot>(i);
                    const auto& meta = gearMetas[i];
                    const auto& inp = gearInputs[i];
                    const bool reqMet = !snap || !snap->gearSlotReqFailed[i];
                    json ej;
                    ej["slotIndex"] = i;
                    ej["slotLabel"] = EquipSlotLabelKo(slot);
                    ej["isVirtual"] = (slot == Core::EquipSlot::Ring2 || slot == Core::EquipSlot::Belt);
                    ej["occupied"] = meta.occupied;
                    ej["baseFormId"] = meta.baseFormId;
                    ej["uniqueId"] = meta.key.uniqueId;
                    ej["displayName"] = meta.displayName;
                    ej["hasPoERecord"] = meta.hasPoERecord;
                    ej["rarity"] = meta.hasPoERecord ? RarityStr(meta.record.rarity) : "normal";
                    ej["requirementMet"] = reqMet;
                    if (meta.occupied) {
                        const Core::PoEItemRecord* recPtr = meta.hasPoERecord ? &meta.record : nullptr;
                        const auto card = Core::ItemFormatter::FormatItem(
                            recPtr, meta.displayName, slot, inp, reqMet, *g_itemData);
                        ej["card"] = SerializeFormattedCard(card);
                        json canFlags;
                        json canReasons;
                        BuildCanApplyOrbData(
                            recPtr, meta.slotGroup, meta.defenseSubtype, meta.weaponTag, meta.isAmulet,
                            meta.baseFormId, state.exileLevel, canFlags, canReasons);
                        ej["canApplyOrb"] = std::move(canFlags);
                        ej["canApplyOrbReason"] = std::move(canReasons);
                    }
                    eqArr.push_back(std::move(ej));
                }
                gearJ["equippedSlots"] = std::move(eqArr);

                const auto bagItems = CraftingRuntime::ListPlayerCraftableItems(player);
                json bagArr = json::array();
                for (const auto& b : bagItems) {
                    auto* baseForm = RE::TESForm::LookupByID<RE::TESBoundObject>(b.baseFormId);
                    const Core::PoEItemRecord* recPtr = b.hasPoERecord ? &b.record : nullptr;
                    auto slotInp = baseForm
                        ? EquipmentSync::BuildSlotInput(baseForm, recPtr, state.exileLevel, *g_itemData)
                        : Core::EquippedSlotInput{};
                    if (b.slotGroup == Core::TokenSlotGroup::Map && !recPtr) {
                        const auto localId = FormIds::ResolveLocalFormIdIfOurs(b.baseFormId);
                        if (const auto tier = FormIds::MapTierFromLocalFormId(localId); tier.has_value()) {
                            slotInp.itemLevel = Core::MapSystem::MonsterLevelForTier(*tier);
                        }
                    }
                    // 검수 Major #4: StatEngine과 동일하게 exileLevel >= reqLevel 포함 4조건 모두 판정
                    const bool reqMet = !snap ||
                        (snap->exileLevel >= slotInp.reqLevel &&
                         snap->str >= slotInp.reqStr &&
                         snap->dex >= slotInp.reqDex &&
                         snap->intel >= slotInp.reqInt);
                    auto card = Core::ItemFormatter::FormatItem(
                        recPtr, b.displayName, b.equipSlot, slotInp, reqMet, *g_itemData);
                    const bool isJewel = (b.slotGroup == Core::TokenSlotGroup::Jewel);
                    const bool isMap = (b.slotGroup == Core::TokenSlotGroup::Map);
                    if (isJewel) {
                        card.slotLabel = "주얼";
                    } else if (isMap) {
                        card.slotLabel = "지도";
                    }
                    json canFlags;
                    json canReasons;
                    BuildCanApplyOrbData(
                        recPtr, b.slotGroup, b.defenseSubtype, b.weaponTag, b.isAmulet,
                        b.baseFormId, state.exileLevel, canFlags, canReasons, b.jewelColor);
                    const bool isBelt = (b.slotGroup == Core::TokenSlotGroup::Belt);
                    const bool isRing = (!isJewel && !isBelt && !isMap && (b.equipSlot == Core::EquipSlot::Ring1 || b.equipSlot == Core::EquipSlot::Ring2));
                    bagArr.push_back(json{
                        { "baseFormId", b.baseFormId },
                        { "uniqueId", b.uniqueId },
                        { "count", b.count },
                        { "equipped", b.equipped },
                        { "isVirtualEquipped", b.isVirtualEquipped },
                        { "isRing", isRing },
                        { "isBelt", isBelt },
                        { "isJewel", isJewel },
                        { "isMap", isMap },
                        { "jewelColor", b.jewelColor },
                        { "displayName", b.displayName },
                        { "slotIndex", static_cast<std::size_t>(b.equipSlot) },
                        { "slotGroup", static_cast<std::uint8_t>(b.slotGroup) },
                        { "slotLabel", isJewel ? "주얼" : (isMap ? "지도" : EquipSlotLabelKo(b.equipSlot)) },
                        { "hasPoERecord", b.hasPoERecord },
                        { "rarity", b.hasPoERecord ? RarityStr(b.record.rarity) : "normal" },
                        { "card", SerializeFormattedCard(card) },
                        { "canApplyOrb", std::move(canFlags) },
                        { "canApplyOrbReason", std::move(canReasons) }
                    });
                }
                gearJ["bagItems"] = std::move(bagArr);

                // 5단계(결정 162): 벨트 참(Charms) 슬롯 + 가방 보유 참 직렬화 (잠긴 칸 보유 참 회수 포함)
                // 결정 362: 참이 꺼져 있으면 열린 칸 0·빈 목록만 보낸다(제작이 켜져 있어도).
                const bool charmsEnabled = Core::ActiveContentFeatures().charms;
                json charmsJ;
                if (charmsEnabled) {
                    const std::uint8_t unlockedCharms = g_charmSystem ? g_charmSystem->UnlockedSlots() : 0;
                    const auto liveCharmSlots = g_charmSystem ? g_charmSystem->Slots() : state.charmSlots;
                    const auto activeBonuses = g_charmSystem ? g_charmSystem->ComputeActiveBonuses() : Core::CharmActiveBonuses{};
                    charmsJ["unlockedSlots"] = unlockedCharms;
                    json cSlots = json::array();
                    for (std::size_t ci = 0; ci < Core::kMaxCharmSlots; ++ci) {
                        const auto& cs = liveCharmSlots[ci];
                        const auto* cMeta = g_itemData->FindCharm(cs.kind);
                        const bool isAct = cs.occupied &&
                            ((activeBonuses.activeMask & static_cast<std::uint8_t>(1u << static_cast<std::uint8_t>(cs.kind))) != 0);
                        cSlots.push_back(json{
                            { "slotIndex", ci },
                            { "occupied", cs.occupied },
                            { "locked", ci >= unlockedCharms },
                            { "kind", static_cast<std::uint8_t>(cs.kind) },
                            { "koName", cMeta ? cMeta->koName : std::string("참") },
                            { "koDesc", cMeta ? cMeta->koDesc : std::string() },
                            { "charges", std::round(cs.charges) },
                            { "maxCharges", std::round(Core::CharmSystem::kMaxCharges) },
                            { "active", isAct }
                        });
                    }
                    charmsJ["slots"] = std::move(cSlots);
                    const auto charmBagCounts = CraftingRuntime::CountAllCharms(player);
                    json cBag = json::array();
                    for (std::size_t ck = 0; ck < Core::kCharmKindCount; ++ck) {
                        const auto kind = static_cast<Core::CharmKind>(ck);
                        const auto* cMeta = g_itemData->FindCharm(kind);
                        cBag.push_back(json{
                            { "kind", ck },
                            { "koName", cMeta ? cMeta->koName : std::string("참") },
                            { "koDesc", cMeta ? cMeta->koDesc : std::string() },
                            { "count", charmBagCounts[ck] }
                        });
                    }
                    charmsJ["bagCounts"] = std::move(cBag);
                } else {
                    charmsJ["unlockedSlots"] = 0;
                    charmsJ["slots"] = json::array();
                    charmsJ["bagCounts"] = json::array();
                }
                gearJ["charms"] = std::move(charmsJ);

                // 쥬얼러 오브 대상 젬 목록(장착 스킬/발동 젬 + 발동 젬 내부 주문 젬)
                json jewArr = json::array();
                for (std::size_t i = 0; i < state.slots.size(); ++i) {
                    const auto& s = state.slots[i];
                    if (!s.occupied) {
                        continue;
                    }
                    // 세계 세대에서 쓸 수 없는 젬(구판·미준비)은 쥬얼러 대상이 아니다.
                    const bool isNativeSpell = gemGeneration >= 1 && Core::IsNativeSpellId(s.gem.gemId);
                    if (!isNativeSpell && !Core::GemForms::AllowsExecution(gemGeneration, s.gem.gemId)) {
                        continue;
                    }
                    Core::GemKind rootKind = Core::GemKind::Unknown;
                    if (isNativeSpell) {
                        rootKind = Core::GemKind::Spell;
                    } else if (g_dataPack) {
                        if (const auto* def = g_dataPack->FindGem(s.gem.gemId, gemGeneration)) {
                            rootKind = def->kind;
                        }
                    }
                    if (rootKind != Core::GemKind::Support && rootKind != Core::GemKind::Aura &&
                        rootKind != Core::GemKind::Herald && rootKind != Core::GemKind::Unknown) {
                        std::string rootName = DisplayGemName(s.gem.gemId);
                        if (isNativeSpell) {
                            if (const auto desc = NativeSpellRuntime::DescribeBindingId(s.gem.gemId)) {
                                rootName = desc->displayName;
                            }
                        }
                        jewArr.push_back(json{
                            { "slotIndex", i },
                            { "triggeredSpellInstanceId", 0 },
                            { "label", isNativeSpell
                                ? std::format("칸 {} · {}", i + 1, rootName)
                                : std::format("칸 {} · {} Lv.{}", i + 1, rootName, s.gem.level) },
                            { "gemId", s.gem.gemId },
                            { "name", rootName },
                            { "level", s.gem.level },
                            { "socketCount", s.gem.socketCount },
                            { "maxSockets", Core::kMaxGemSockets },
                            { "canExpand", s.gem.socketCount < Core::kMaxGemSockets }
                        });
                    }
                    if (rootKind == Core::GemKind::Trigger && !Core::GemForms::HoldsSkillGem(s.gem.gemId)) {
                        for (const auto& sp : s.gem.socketedGems) {
                            if (!Core::GemForms::AllowsExecution(gemGeneration, sp.gemId)) {
                                continue;
                            }
                            const auto spName = DisplayGemName(sp.gemId);
                            jewArr.push_back(json{
                                { "slotIndex", i },
                                { "triggeredSpellInstanceId", sp.instanceId },
                                { "label", std::format("칸 {} > {} Lv.{}", i + 1, spName, sp.level) },
                                { "gemId", sp.gemId },
                                { "name", spName },
                                { "level", sp.level },
                                { "socketCount", sp.socketCount },
                                { "maxSockets", Core::kMaxGemSockets },
                                { "canExpand", sp.socketCount < Core::kMaxGemSockets }
                            });
                        }
                    }
                }
                gearJ["jewellerTargets"] = std::move(jewArr);
            }
            root["gear"] = std::move(gearJ);
            const auto features = Core::ActiveContentFeatures();
            if (g_gen1Items && gemGeneration != 0 && (features.identification || features.equipmentStats)) {
                const auto wisdom = static_cast<std::size_t>(Core::CurrencyKind::ScrollOfWisdom);
                root["gen1Gear"] = BuildGen1GearPayload(player, state.exileLevel, snap.get(), currencyCounts[wisdom]);
            }

            // 6단계(결정 166): 지도 장치·아틀라스·4차 전직 결투장·안전 제거 탭 페이로드
            {
                json mapsJ;
                const auto& mapPack = MapPackRuntime::Manifest();
                const auto& packError = MapPackRuntime::UnavailableReason();
                mapsJ["packAvailable"] = packError.empty();
                mapsJ["packUnavailableReason"] = packError;
                mapsJ["usesRevives"] = gemGeneration == 1;
                mapsJ["deathInterceptEnabled"] = std::atomic_ref(g_config->mapDeathInterceptEnabled).load(std::memory_order_relaxed);
                mapsJ["lastEndReason"] = MapDeviceRuntime::GetLastEndReason();
                const bool entryDisabled = !Core::ActiveContentFeatures().mapEntry;
                mapsJ["entryDisabled"] = entryDisabled;
                mapsJ["entryDisabledReason"] = entryDisabled
                    ? "현재 콘텐츠 팩에서 지도 입장이 비활성화되어 있습니다."
                    : "";
                mapsJ["arenaDungeonName"] = mapPack.arena.name;
                const auto travel = MapDeviceRuntime::GetTravelStatus(player);
                g_panelMapTravel = travel;
                mapsJ["travelInProgress"] = travel.kind.has_value();
                mapsJ["travelKind"] = travel.kind ? MapTravelLabel(*travel.kind) : std::string_view{};
                mapsJ["inPackCell"] = travel.inPackCell;
                mapsJ["unauthorizedInPackCell"] = travel.unauthorized;
                mapsJ["canRetryReturn"] = travel.canRetryReturn;
                const auto atlasPts = Core::MapSystem::CountAtlasTierPoints(state.atlas.completedTierMask);
                const auto msPts = Core::MapSystem::CountMilestonePassivePoints(state.tree.ascendancyMilestonesBitmask);
                json tierDefs = json::array();
                for (std::uint8_t t = Core::kMinMapTier; t <= Core::kMaxMapTier; ++t) {
                    const auto* dungeon = mapPack.ForTier(t);
                    const bool done = (state.atlas.completedTierMask & static_cast<std::uint16_t>(1u << (t - 1u))) != 0u;
                    tierDefs.push_back(json{
                        { "tier", t },
                        { "areaLevel", Core::MapSystem::MonsterLevelForTier(t) },
                        { "dungeonName", dungeon ? dungeon->name : "" },
                        { "theme", dungeon ? MapDungeonTypeLabel(dungeon->type) : "" },
                        { "completed", done }
                    });
                }
                mapsJ["atlas"] = json{
                    { "completedTierMask", state.atlas.completedTierMask },
                    { "atlasTierPoints", atlasPts },
                    { "milestonePassivePoints", msPts },
                    { "totalBonusPoints", atlasPts + msPts },
                    { "totalMapsCleared", state.atlas.totalMapsCleared },
                    { "highestTierCleared", state.atlas.highestTierCleared },
                    { "bonusIiqPct", Core::MapSystem::AtlasBonusIiqPct(state.atlas.completedTierMask) },
                    { "bonusIirPct", Core::MapSystem::AtlasBonusIirPct(state.atlas.completedTierMask) },
                    { "firstTributeGiven", gemGeneration == 1 ? state.atlas.firstT11TributeGiven : state.atlas.firstTributeGiven },
                    { "tiers", std::move(tierDefs) }
                };

                const auto activeMap = MapDeviceRuntime::GetActiveMapStateCopy();
                const auto* activeDungeon = mapPack.ForRun(activeMap);
                json activeModLines = json::array();
                for (const auto& af : activeMap.mods) {
                    activeModLines.push_back(Core::MapSystem::FormatMapModKoreanLine(af));
                }
                mapsJ["active"] = json{
                    { "active", activeMap.active },
                    { "isArena4", activeMap.isArena4 },
                    { "inMapCell", MapDeviceRuntime::IsPlayerInActiveMapCell() },
                    { "bossKilled", activeMap.bossKilled },
                    { "failed", activeMap.failed },
                    { "endRequested", activeMap.endRequested },
                    { "tier", activeMap.tier },
                    { "areaLevel", activeMap.active ? (activeMap.isArena4 ? Core::kArena4MonsterLevel : Core::MapSystem::MonsterLevelForTier(activeMap.tier)) : 0u },
                    { "dungeonName", activeDungeon ? activeDungeon->name : "" },
                    { "portalsRemaining", activeMap.portalsRemaining },
                    { "revivesRemaining", activeMap.revivesRemaining },
                    { "portalsTotal", activeMap.isArena4 ? Core::kArena4MaxPortals : Core::kNormalMapMaxPortals },
                    { "arenaPhase", activeMap.arenaPhase },
                    { "modLines", std::move(activeModLines) },
                    { "iiqPct", activeMap.summary.bonusIiqPct },
                    { "iirPct", activeMap.summary.bonusIirPct },
                    { "packSizePct", activeMap.summary.packSizePct }
                };

                mapsJ["tributeCount"] = MapDeviceRuntime::CountPlayerTributes(player);
                const auto arenaEntry = Core::MapSystem::GetArena4EntryStatus(state.tree.ascendancyMilestonesBitmask);
                mapsJ["arena4CanEnter"] = arenaEntry.CanEnter();
                mapsJ["arena4MilestonesCompleted"] = arenaEntry.milestonesCompleted;
                mapsJ["ascendancy4Unlocked"] = arenaEntry.denial == Core::Arena4EntryDenial::AlreadyCleared;
                if (rules) {
                    mapsJ["arena4BaseMaxSpirit"] = Core::ComputeSpirit(
                        Core::kArena4PrerequisiteMask | Core::kArena4MilestoneBit, *rules);
                }
                mapsJ["uninstallCleanupArmed"] = MapDeviceRuntime::IsUninstallCleanupArmed();
                if (const auto remaining = MapDeviceRuntime::GetUninstallCleanupRemaining(state)) {
                    mapsJ["uninstallCleanupRemaining"] = {
                        { "gems", remaining->gems },
                        { "jewels", remaining->jewels },
                        { "charms", remaining->charms }
                    };
                }

                json bagMapsArr = json::array();
                for (const auto& bm : MapDeviceRuntime::ListPlayerMaps(player)) {
                    bagMapsArr.push_back(json{
                        { "ownerFormId", bm.key.ownerFormId },
                        { "uniqueId", bm.key.uniqueId },
                        { "baseFormId", bm.baseFormId },
                        { "tier", bm.tier },
                        { "count", bm.count },
                        { "tracked", bm.tracked },
                        { "rarity", RarityStr(bm.rarity) },
                        { "displayName", bm.displayName },
                        { "modLines", bm.modLines },
                        { "iiqPct", bm.summary.bonusIiqPct },
                        { "iirPct", bm.summary.bonusIirPct },
                        { "packSizePct", bm.summary.packSizePct }
                    });
                }
                mapsJ["bagMaps"] = std::move(bagMapsArr);
                root["maps"] = std::move(mapsJ);
            }

            // C-28: 비-UTF-8 모드 아이템 이름이 있어도 패널 JSON 전체가 예외로 소실되지 않도록 대체 문자로 직렬화한다.
            return root.dump(-1, ' ', false, json::error_handler_t::replace);
        }

        // 주 갱신 스레드 전용: 스킬 탭 실시간 갱신(메타 에너지·버프)에 마지막으로 보낸 값과 다음 확인 시각.
        std::string g_lastSkillRuntimePayload;
        std::chrono::steady_clock::time_point g_nextSkillRuntimeCheck{};
        constexpr auto kSkillRuntimeCheckInterval = std::chrono::milliseconds(250);

        void PushPanelStateToJs()
        {
            if (!UiHost::ViewUsable(UiHost::View::Panel) || !g_panelDomReady.load(std::memory_order_acquire)) {
                return;
            }
            const std::string payload = BuildPanelPayloadJson();
            if (payload == "{}") {
                return;
            }
            UiHost::Call(UiHost::View::Panel, kJsUpdatePanel, payload.c_str());
            // 패널 전체에 같은 값이 실렸으므로 실시간 갱신은 그 뒤에 바뀐 것만 보낸다.
            g_lastSkillRuntimePayload = BuildSkillRuntimePayload(SaveLoad::GetStateCopy());
        }

        // 스킬 탭이 열린 동안 0.25초마다 메타 에너지·버프 상태를 보고, 바뀌었을 때만 JS로 보낸다.
        void PushSkillRuntimeIfChanged()
        {
            const auto now = std::chrono::steady_clock::now();
            if (now < g_nextSkillRuntimeCheck) {
                return;
            }
            g_nextSkillRuntimeCheck = now + kSkillRuntimeCheckInterval;
            auto payload = BuildSkillRuntimePayload(SaveLoad::GetStateCopy());
            if (payload == g_lastSkillRuntimePayload) {
                return;
            }
            UiHost::Call(UiHost::View::Panel, kJsUpdateSkillRuntime, payload.c_str());
            g_lastSkillRuntimePayload = std::move(payload);
        }

        // 명령을 처리하는 동안 보내는 알림에 그 명령의 op·reqId(와 결과 정보)를 싣는다. UI는 이것으로
        // 응답을 자기 요청에 맞춰 붙이고, 다른 명령의 알림은 전역 알림으로 둔다(주 스레드 전용).
        struct ToastCommandContext
        {
            std::string op;
            std::uint64_t reqId = 0;
            json extra = json::object();
        };
        ToastCommandContext* g_toastContext = nullptr;

        class ScopedToastContext
        {
        public:
            explicit ScopedToastContext(ToastCommandContext& context) :
                previous_(std::exchange(g_toastContext, &context))
            {}
            ~ScopedToastContext() { g_toastContext = previous_; }
            ScopedToastContext(const ScopedToastContext&) = delete;
            ScopedToastContext& operator=(const ScopedToastContext&) = delete;

        private:
            ToastCommandContext* previous_;
        };

        void PushToastToJs(bool ok, const std::string& message)
        {
            if (!UiHost::ViewUsable(UiHost::View::Panel) || !g_panelDomReady.load(std::memory_order_acquire)) {
                return;
            }
            json j{ { "ok", ok }, { "message", message } };
            if (g_toastContext) {
                if (!g_toastContext->op.empty()) {
                    j["op"] = g_toastContext->op;
                }
                if (g_toastContext->reqId > 0) {
                    j["reqId"] = g_toastContext->reqId;
                }
                for (const auto& [key, value] : g_toastContext->extra.items()) {
                    j[key] = value;
                }
            }
            const std::string payload = j.dump(-1, ' ', false, json::error_handler_t::replace);
            UiHost::Call(UiHost::View::Panel, kJsToast, payload.c_str());
        }

        // ---- 지연 키 차단 훅(프로토타입 4 검증: 최초 패널 열기 시 설치해 타 ImGui 모드보다 선점) ----
        bool HideKeyFromOthers(const RE::InputEvent& event)
        {
            if (event.GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                return false;
            }
            const bool open = g_panelOpen.load(std::memory_order_acquire);
            if (const auto* btn = event.AsButtonEvent()) {
                const auto code = btn->GetIDCode();
                if (code >= g_hiddenKeys.size()) {
                    return false;
                }
                if (g_hiddenKeys.test(code)) {
                    if (!btn->IsPressed()) {
                        g_hiddenKeys.reset(code);
                    }
                    return true;
                }
                if (open && btn->IsDown()) {
                    g_hiddenKeys.set(code);
                    return true;
                }
                return false;
            }
            return open && event.GetEventType() == RE::INPUT_EVENT_TYPE::kChar;
        }

        void OpenPanelOnMainThread(std::uint8_t targetTab, bool layout = false);

        void SwitchTabOnMainThread(std::uint8_t targetTab)
        {
            const std::uint8_t prev = g_activeTab.exchange(targetTab, std::memory_order_acq_rel);
            if (targetTab != kTabTree) {
                g_searchFocused.store(false, std::memory_order_release);
            }
            if (prev != targetTab || g_panelOpen.load(std::memory_order_acquire)) {
                PushPanelStateToJs();
            }
        }

        void TogglePanelOnMainThread(Core::PanelAction action)
        {
            // 단축키 순서의 앞 넷은 탭 번호와 같다. 화면 배치는 탭이 아니다.
            static_assert(static_cast<std::uint8_t>(Core::PanelAction::Skills) == kTabSkills &&
                static_cast<std::uint8_t>(Core::PanelAction::Tree) == kTabTree &&
                static_cast<std::uint8_t>(Core::PanelAction::Gear) == kTabGear &&
                static_cast<std::uint8_t>(Core::PanelAction::Maps) == kTabMaps);
            const bool layout = action == Core::PanelAction::Layout;
            const auto tab = layout ? kTabSkills : static_cast<std::uint8_t>(action);
            if (!g_panelOpen.load(std::memory_order_acquire)) {
                OpenPanelOnMainThread(tab, layout);
            } else if (!layout && g_activeTab.load(std::memory_order_acquire) == tab) {
                UiBridge::ClosePanelOnMainThread();
            } else if (!layout) {
                SwitchTabOnMainThread(tab);
            }
        }

        void HandleKeyboardEvents(RE::InputEvent* events)
        {
            if (!ModState::AllowsGameplay() || !g_config || !g_queue) {
                return;
            }
            // 결정 556: 설정 메뉴(SKSE Menu Framework)가 입력을 쥔 동안 누른 키로 패널을 열지 않는다(단축키를 바꾸려고 누른 키 포함).
            if (SettingsMenu::IsBlockingInput()) {
                return;
            }
            const auto generation = g_queue->CurrentGeneration();
            const auto settings = UserSettingsStore::Get();
            const bool open = g_panelOpen.load(std::memory_order_acquire);

            for (auto* ev = events; ev; ev = ev->next) {
                const auto* btn = ev->AsButtonEvent();
                if (!btn || btn->GetDevice() != RE::INPUT_DEVICE::kKeyboard) {
                    continue;
                }
                const auto code = btn->GetIDCode();

                if (!btn->IsDown()) {
                    continue;
                }

                // 결정 311: 패널이 열린 동안의 탭 단축키·Esc는 페이지가 받는다(Magelight UI 모드는 게임의 키보드 읽기를 막음).
                // 여기서는 닫힌 패널을 여는 것만 한다.
                if (open || code == 0) {
                    continue;
                }

                const auto found = std::ranges::find(settings->keys, code);
                if (found == settings->keys.end()) {
                    continue;
                }
                const auto action = static_cast<Core::PanelAction>(found - settings->keys.begin());
                g_queue->EnqueueForGeneration(generation, [action]() { TogglePanelOnMainThread(action); });
            }
        }

        struct InputDispatchHook
        {
            static void Thunk(RE::BSTEventSource<RE::InputEvent*>* a_source, RE::InputEvent* const* a_events)
            {
                const auto callOrig = [&](RE::InputEvent* const* evs) {
                    const auto orig = originalAddr.load(std::memory_order_acquire);
                    if (orig != 0) {
                        using Fn = void (*)(RE::BSTEventSource<RE::InputEvent*>*, RE::InputEvent* const*);
                        reinterpret_cast<Fn>(orig)(a_source, evs);
                    }
                };

                if (!ModState::AllowsGameplay() || !a_events || !*a_events) {
                    callOrig(a_events);
                    return;
                }

                HandleKeyboardEvents(*a_events);

                if (!g_panelOpen.load(std::memory_order_acquire) && g_hiddenKeys.none() && !SkillCombo::InUse()) {
                    callOrig(a_events);
                    return;
                }

                RE::InputEvent* head = nullptr;
                RE::InputEvent* tail = nullptr;
                for (auto* ev = *a_events; ev;) {
                    auto* next = ev->next;
                    if (!HideKeyFromOthers(*ev) && !SkillCombo::Hide(*ev)) {
                        if (tail) {
                            tail->next = ev;
                        } else {
                            head = ev;
                        }
                        tail = ev;
                    }
                    ev = next;
                }
                if (tail) {
                    tail->next = nullptr;
                }
                RE::InputEvent* const remaining = head;
                callOrig(&remaining);
            }

            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        bool InstallDeferredInputHook()
        {
            if (g_inputHooked) {
                return true;
            }
            const REL::Relocation<std::uintptr_t> target{ RELOCATION_ID(67315, 68617), 0x7B };
            const auto site = target.address();
            const auto textSeg = REL::Module::get().segment(REL::Segment::textx);
            if (site < textSeg.address() || site + 5 > textSeg.address() + textSeg.size()) {
                return false;
            }
            const auto* bytes = reinterpret_cast<const std::uint8_t*>(site);
            if (bytes[0] != 0xE8) {
                SKSE::log::warn("UiBridge: InputDispatch site 0x{:X} is not an E8 call; keyboard blocking disabled.", site);
                return false;
            }
            auto& trampoline = SKSE::GetTrampoline();
            if (trampoline.free_size() < 14) {
                SKSE::log::error("UiBridge: insufficient trampoline space for InputDispatchHook.");
                return false;
            }
            std::int32_t rel32 = 0;
            std::memcpy(&rel32, bytes + 1, sizeof(rel32));
            const auto preTarget = static_cast<std::uintptr_t>(
                static_cast<std::intptr_t>(site + 5) + static_cast<std::intptr_t>(rel32));
            InputDispatchHook::originalAddr.store(preTarget, std::memory_order_release);
            const auto prev = trampoline.write_call<5>(site, InputDispatchHook::Thunk);
            InputDispatchHook::originalAddr.store(prev, std::memory_order_release);
            g_inputHooked = true;
            SKSE::log::info("UiBridge: deferred InputDispatchHook installed at 0x{:X}.", site);
            return true;
        }

        class PreHookInputSink final : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            static PreHookInputSink& Get()
            {
                static PreHookInputSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                RE::InputEvent* const* a_events,
                RE::BSTEventSource<RE::InputEvent*>*) override
            {
                if (a_events && *a_events && !g_inputHooked) {
                    HandleKeyboardEvents(*a_events);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            PreHookInputSink() = default;
        };

        class OtherMenuCloseSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            static OtherMenuCloseSink& Get()
            {
                static OtherMenuCloseSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent* event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!event) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                const std::string_view name = event->menuName.empty() ? std::string_view{} : std::string_view(event->menuName.c_str());
                if (!event->opening) {
                    // 담금질은 장착 사건을 내지 않는다. 품질에 맞춘 피해는 제작을 마칠 때 다시 읽는다(결정 549).
                    if (name == RE::CraftingMenu::MENU_NAME) EquipmentSync::MarkDirty();
                    return RE::BSEventNotifyControl::kContinue;
                }
                if (g_panelOpen.load(std::memory_order_acquire) && !IsIgnoredMenuForAutoClose(name)) {
                    g_needCloseOnMain.store(true, std::memory_order_release);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            OtherMenuCloseSink() = default;
        };

        bool ReadBoundedInt(const json& obj, const char* key, std::int64_t minVal, std::int64_t maxVal, std::int64_t& out)
        {
            if (!obj.contains(key) || !obj[key].is_number_integer()) {
                return false;
            }
            const auto v = obj[key].get<std::int64_t>();
            if (v < minVal || v > maxVal) {
                return false;
            }
            out = v;
            return true;
        }

        // ---- JS -> C++ 명령 처리(Magelight 페이지 스레드에서 오므로 반드시 CommandQueue로 이연) ----
        void ExecuteCommandOnMainThread(const std::string& rawJson, std::uint64_t mapRunId,
            std::pair<bool, std::string>* testResult = nullptr)
        {
            if (!g_dataPack || !g_config || !g_statEngine) {
                return;
            }
            try {
                const json cmd = json::parse(rawJson);
                if (!cmd.is_object()) {
                    SKSE::log::warn("UiBridge: ignoring non-object JS command.");
                    return;
                }

                const std::string op = cmd.contains("op") && cmd["op"].is_string() ? cmd["op"].get<std::string>() : "";
                ToastCommandContext toastContext{ op };
                if (const auto reqField = cmd.find("reqId"); reqField != cmd.end() && reqField->is_number_unsigned()) {
                    toastContext.reqId = reqField->get<std::uint64_t>();
                }
                const ScopedToastContext toastScope(toastContext);
                const auto content = SaveLoad::GetContentGeneration();
                const std::string_view expectedBuildId = content ? std::string_view(content->buildId) : std::string_view{};
                const auto buildField = cmd.find("buildId");
                const std::string_view receivedBuildId = buildField != cmd.end() && buildField->is_string()
                    ? std::string_view(buildField->get_ref<const std::string&>()) : std::string_view{};
                const auto protocolField = cmd.find("uiProtocol");
                std::optional<std::uint64_t> receivedProtocol;
                if (protocolField != cmd.end() && protocolField->is_number_unsigned()) {
                    receivedProtocol = protocolField->get<std::uint64_t>();
                }

                const auto buildCheck = UiBuildCheck::Evaluate(
                    receivedBuildId, receivedProtocol, expectedBuildId, UiBuildCheck::kUiProtocolVersion);
                const bool mismatchChanged = g_uiBuildMismatch != !buildCheck.match;
                g_uiBuildMismatch = !buildCheck.match;
                if (g_uiBuildMismatch) {
                    if (!g_uiBuildMismatchOverflowLogged) {
                        auto key = std::tuple{
                            buildField != cmd.end() ? buildField->dump() : "<missing>",
                            protocolField != cmd.end() ? protocolField->dump() : "<missing>",
                            std::string(expectedBuildId) };
                        if (g_loggedUiBuildMismatches.size() < kMaxLoggedUiBuildMismatches) {
                            const auto [logged, inserted] = g_loggedUiBuildMismatches.insert(std::move(key));
                            if (inserted) {
                                const auto& [loggedBuildId, loggedProtocol, loggedExpectedBuildId] = *logged;
                                SKSE::log::warn(
                                    "UiBridge: {} (received buildId={}, uiProtocol={}; expected buildId=\"{}\", uiProtocol={}).",
                                    buildCheck.reason, loggedBuildId, loggedProtocol, loggedExpectedBuildId,
                                    UiBuildCheck::kUiProtocolVersion);
                            }
                        } else if (!g_loggedUiBuildMismatches.contains(key)) {
                            g_uiBuildMismatchOverflowLogged = true;
                            SKSE::log::warn("UiBridge: 추가 불일치는 생략합니다.");
                        }
                    }
                    if (UiBuildCheck::ClassifyOperation(op) == UiBuildCheck::OperationKind::StateChanging) {
                        if (testResult) {
                            *testResult = { false, "UI 판이 모드 DLL과 맞지 않습니다." };
                        }
                        PushToastToJs(false, "UI 판이 모드 DLL과 맞지 않습니다. 모드를 다시 설치하거나 게임을 다시 시작하세요.");
                        // 일반 명령과 같은 토스트·패널 갱신으로 거부 결과를 돌려준다.
                        PushPanelStateToJs();
                        return;
                    }
                }

                // 검수 C1/M4: close, refresh, treeSearchFocus, gearShown, switchTab은 reqId·사망 검사보다 먼저 처리해 포커스 해제 누락을 차단한다.
                if (op == "choiceTrialResult") {
                    if (buildCheck.match && AutoTest::IsChoiceTrial() && cmd.contains("stage") && cmd["stage"].is_string() &&
                        cmd.contains("detail") && cmd["detail"].is_string() && cmd.contains("ok") && cmd["ok"].is_boolean()) {
                        AutoTest::OnChoiceTrialResult(cmd["stage"].get_ref<const std::string&>(), cmd["ok"].get<bool>(),
                            cmd["detail"].get_ref<const std::string&>());
                    }
                    return;
                }
                if (op == "close") {
                    UiBridge::ClosePanelOnMainThread();
                    return;
                }
                if (op == "refresh") {
                    PushPanelStateToJs();
                    return;
                }
                if (op == "treeSearchFocus") {
                    const bool focused = cmd.contains("focused") && cmd["focused"].is_boolean() && cmd["focused"].get<bool>();
                    const bool active = focused && g_panelOpen.load(std::memory_order_acquire) &&
                        (g_activeTab.load(std::memory_order_acquire) == kTabTree);
                    g_searchFocused.store(active, std::memory_order_release);
                    if (mismatchChanged && g_panelOpen.load(std::memory_order_acquire)) {
                        PushPanelStateToJs();
                    }
                    return;
                }
                if (op == "gearShown") {
                    std::vector<RE::FormID> forms;
                    if (const auto it = cmd.find("forms"); it != cmd.end() && it->is_array()) {
                        for (const auto& form : *it) {
                            if (form.is_number_unsigned() && form.get<std::uint64_t>() <= std::numeric_limits<RE::FormID>::max()) {
                                forms.push_back(form.get<RE::FormID>());
                            }
                        }
                    }
                    GearPictures::SetShown(std::move(forms));
                    return;
                }
                if (op == "switchTab") {
                    const std::string tab = cmd.contains("tab") && cmd["tab"].is_string() ? cmd["tab"].get<std::string>() : "skills";
                    SwitchTabOnMainThread(TabIdFromName(tab));
                    return;
                }

                // 결정 556: 화면 배치 저장. 세이브가 아니라 설정 파일에 남기므로 게임 상태 검사보다 앞에 둔다.
                if (op == "saveHudLayout") {
                    Core::HudLayout layout = UserSettingsStore::Get()->hud;
                    std::string error = "pieces is missing";
                    const bool valid = cmd.contains("pieces") && Core::ReadHudLayout(cmd["pieces"], layout, error);
                    const bool saved = valid && UserSettingsStore::Update([&](Core::UserSettings& s) { s.hud = layout; });
                    const std::string message = saved ? "화면 배치를 저장했습니다."
                        : valid ? "화면 배치를 파일에 쓰지 못했습니다. 게임을 끄면 이번에 바꾼 자리가 사라집니다."
                                : "화면 배치에 잘못된 값이 있어 저장하지 않았습니다.";
                    if (!valid) {
                        SKSE::log::warn("UiBridge: rejected HUD layout ({}).", error);
                    }
                    if (testResult) {
                        *testResult = { saved, message };
                    }
                    if (!saved) {
                        // 배치 화면만 열었으면 저장과 함께 닫히므로 게임 화면에도 알린다.
                        RE::SendHUDMessage::ShowHUDMessage(("[" POE_MOD_TITLE "] " + message).c_str());
                    }
                    PushToastToJs(saved, message);
                    PushPanelStateToJs();
                    return;
                }

                if (!ModState::AllowsGameplay()) {
                    if (testResult) {
                        *testResult = { false, "모드가 보존 모드라 상태를 바꿀 수 없습니다." };
                    }
                    return;
                }

                // 결정 137(마): 중복 요청 번호 거절
                std::uint64_t reqId = 0;
                if (cmd.contains("reqId") && cmd["reqId"].is_number_unsigned()) {
                    reqId = cmd["reqId"].get<std::uint64_t>();
                }
                if (reqId > 0) {
                    const auto prevReq = g_lastProcessedReqId.load(std::memory_order_acquire);
                    if (reqId <= prevReq) {
                        return;
                    }
                    g_lastProcessedReqId.store(reqId, std::memory_order_release);
                }

                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || !player->Is3DLoaded() || player->IsDead()) {
                    if (testResult) {
                        *testResult = { false, "지금은 변경할 수 없습니다." };
                    }
                    PushToastToJs(false, "지금은 변경할 수 없습니다.");
                    return;
                }
                if (MapDeviceRuntime::IsUninstallCleanupArmed() && op != "mapSafeEscape") {
                    if (testResult) {
                        *testResult = { false, "안전 제거 정리 완료 상태입니다." };
                    }
                    PushToastToJs(false, "안전 제거 정리 완료 상태입니다. 저장 후 게임을 종료하세요.");
                    PushPanelStateToJs();
                    return;
                }

                if (op == "selectTotem") {
                    constexpr auto last = static_cast<std::int64_t>(Core::TotemKind::Count);
                    std::int64_t selection{}, expected{};
                    bool ok = false;
                    if (reqId && buildCheck.match && g_treeData && g_treeData->UsesChoiceRules() &&
                        g_activeTab.load(std::memory_order_acquire) == kTabSkills &&
                        g_statEngine && g_dataPack && g_config &&
                        ReadBoundedInt(cmd, "selection", 0, last, selection) &&
                        ReadBoundedInt(cmd, "expected", 0, last, expected)) {
                        (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                        const auto snap = g_statEngine->GetSnapshot();
                        ok = snap && TotemRuntime::Available(*snap) &&
                            TotemRuntime::Selection() == expected && TotemRuntime::SetSelection(static_cast<std::uint8_t>(selection));
                    }
                    const std::string message = ok ? "다음 설치부터 선택한 토템을 사용합니다."
                                                   : "토템 선택이 바뀌었습니다. 현재 설정을 확인해 주세요.";
                    if (testResult) *testResult = { ok, message };
                    PushToastToJs(ok, message);
                    PushPanelStateToJs();
                    return;
                }

                if (op == "claimStarter" || op == "linkStarter") {
                    const bool link = op == "linkStarter";
                    Core::GemTransactionResult result{ false, "시작 젬을 선택할 수 없습니다. 패널을 다시 열어 주세요.", {} };
                    std::int64_t owner = 0, uid = 0;
                    if (reqId && StarterEnabled() && cmd.contains("revision") && cmd["revision"].is_string() &&
                        (!link || (ReadBoundedInt(cmd, "ownerFormId", 1, 0xFFFFFFFFLL, owner) &&
                                   ReadBoundedInt(cmd, "uniqueId", 1, 0xFFFF, uid)))) {
                        EquipmentSync::FlushIfDirty();
                        (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                        SaveLoad::RunSerializedTransaction([&] {
                            const auto stats = g_statEngine->GetSnapshot();
                            if (!stats || !StarterEnabled()) return;
                            auto state = SaveLoad::GetStateCopy();
                            auto spells = NativeSpellRuntime::EnumeratePlayerNativeSpells(player);
                            std::erase_if(spells, [&](const auto& s) {
                                return !NativeSpellRuntime::CanPlayerBindNativeSpell(player, s.bindingId);
                            });
                            const auto ctx = StarterInputs(player, state, *stats, spells);
                            PlayerGemAdapter inventory(player);
                            const auto& revision = cmd["revision"].get_ref<const std::string&>();
                            result = link ? Core::LinkStarter(state, ctx, revision,
                                { static_cast<std::uint32_t>(owner), static_cast<std::uint16_t>(uid) }, inventory) :
                                Core::ClaimStarter(state, ctx, revision, inventory);
                            SaveLoad::UpdateState([&](PersistentState& cur) {
                                cur.nextGemInstanceId = std::max(cur.nextGemInstanceId, state.nextGemInstanceId);
                                if (!result.ok) return;
                                if (link) {
                                    cur.slots = std::move(state.slots);
                                    cur.activeAuraMask = state.activeAuraMask;
                                } else {
                                    cur.starterGrantedIds.swap(state.starterGrantedIds);
                                    cur.starterInstances.swap(state.starterInstances);
                                }
                            });
                        }, true);
                    }
                    if (result.ok && AutoTest::IsDev10Trial()) AutoTest::OnDev10Starter(link);
                    if (result.ok && link) {
                        SaveLoad::SyncStateToStatEngine();
                        (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                        ProxySpellRuntime::SyncProxySpellsFromState();
                        NativeSpellRuntime::SyncBoundSpells();
                    }
                    if (testResult) *testResult = { result.ok, result.message };
                    PushToastToJs(result.ok, result.message);
                    PushPanelStateToJs();
                    return;
                }

                // 5단계(결정 161): 정신력 오라/전령 ON/OFF 토글 명령
                if (op == "toggleAura") {
                    std::int64_t slotVal = -1;
                    CraftActionResult auraRes;
                    if (!ReadBoundedInt(cmd, "slot", 0, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), slotVal)) {
                        auraRes = { false, "잘못된 스킬 칸 번호입니다." };
                    } else {
                        auraRes = CraftingRuntime::ToggleAuraSlot(static_cast<std::uint8_t>(slotVal));
                        if (auraRes.ok) {
                            (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                        }
                    }
                    if (testResult) {
                        *testResult = { auraRes.ok, auraRes.message };
                    }
                    PushToastToJs(auraRes.ok, auraRes.message);
                    PushPanelStateToJs();
                    return;
                }

                // 결정 268(계획 4.3·4.10): 세대 1 미가공 젬 새기기·레벨 올리기
                if (op == "uncutEngrave" || op == "uncutLevelUp") {
                    Core::UncutGemTransactionResult uncutRes;
                    const auto gemGeneration = SaveLoad::WorldGemGeneration();
                    const std::string uncutId = cmd.contains("uncut") && cmd["uncut"].is_string()
                        ? cmd["uncut"].get<std::string>() : std::string();
                    const auto spec = Core::ParseUncutContentId(uncutId);
                    const std::string gemId = cmd.contains("gemId") && cmd["gemId"].is_string()
                        ? cmd["gemId"].get<std::string>() : std::string();
                    if (gemGeneration < 1) {
                        uncutRes.message = "미가공 젬은 세대 1 세계에서만 쓸 수 있습니다.";
                    } else if (!spec) {
                        uncutRes.message = "올바르지 않은 미가공 젬입니다.";
                    } else if (op == "uncutEngrave") {
                        uncutRes = UncutGemRuntime::Engrave(player, *spec, gemId, *g_dataPack);
                        if (uncutRes.ok) {
                            uncutRes.message = spec->kind == Core::UncutGemKind::Support
                                ? std::format("{}을(를) 새겼습니다.", DisplayGemName(gemId))
                                : std::format("{}을(를) {}레벨로 새겼습니다.", DisplayGemName(gemId), uncutRes.resultingLevel);
                        }
                    } else {
                        std::int64_t kindVal = -1;
                        std::int64_t slotVal = 0;
                        std::int64_t socketVal = 0;
                        std::int64_t ownerVal = 0;
                        std::int64_t uidVal = 0;
                        Core::GemUpgradeTarget target;
                        bool valid = ReadBoundedInt(cmd, "targetKind", 0, 3, kindVal);
                        std::uint64_t expectedInstanceId = 0;
                        if (valid) {
                            target.kind = static_cast<Core::GemUpgradeTargetKind>(kindVal);
                            switch (target.kind) {
                            case Core::GemUpgradeTargetKind::SlottedGem:
                                valid = ReadBoundedInt(cmd, "slot", 0, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), slotVal);
                                break;
                            case Core::GemUpgradeTargetKind::MetaSocketedGem:
                                valid = ReadBoundedInt(cmd, "slot", 0, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), slotVal) &&
                                    ReadBoundedInt(cmd, "socketIdx", 0, 16, socketVal);
                                break;
                            case Core::GemUpgradeTargetKind::TrackedBagGem:
                                valid = ReadBoundedInt(cmd, "ownerFormId", 1, 0xFFFFFFFFLL, ownerVal) &&
                                    ReadBoundedInt(cmd, "uniqueId", 1, 0xFFFFLL, uidVal);
                                break;
                            case Core::GemUpgradeTargetKind::PlainBagGem:
                                valid = !gemId.empty();
                                break;
                            }
                            // 칸·메타 소켓은 위치로 가리키므로, 확인할 때 본 젬(인스턴스 번호)이 그대로인지 함께 받는다.
                            const bool byPosition = target.kind == Core::GemUpgradeTargetKind::SlottedGem ||
                                target.kind == Core::GemUpgradeTargetKind::MetaSocketedGem;
                            if (valid && byPosition) {
                                valid = cmd.contains("instanceId") && cmd["instanceId"].is_number_unsigned() &&
                                    cmd["instanceId"].get<std::uint64_t>() > 0;
                                expectedInstanceId = valid ? cmd["instanceId"].get<std::uint64_t>() : 0;
                            }
                        }
                        target.slotIndex = static_cast<std::uint8_t>(slotVal);
                        target.socketIndex = static_cast<std::size_t>(socketVal);
                        target.itemKey = Core::InventoryItemKey{
                            static_cast<std::uint32_t>(ownerVal), static_cast<std::uint16_t>(uidVal) };
                        target.gemId = gemId;
                        if (valid && expectedInstanceId != 0) {
                            const auto current = SaveLoad::GetStateCopy();
                            const auto& slot = current.slots[target.slotIndex];
                            const Core::GemInstance* at = !slot.occupied ? nullptr
                                : target.kind == Core::GemUpgradeTargetKind::SlottedGem ? &slot.gem
                                : target.socketIndex < slot.gem.socketedGems.size() ? &slot.gem.socketedGems[target.socketIndex]
                                : nullptr;
                            if (!at || at->instanceId != expectedInstanceId) {
                                uncutRes.message = "대상 젬이 바뀌었습니다. 다시 골라 주세요.";
                                valid = false;
                            }
                        }
                        if (!valid) {
                            if (uncutRes.message.empty()) {
                                uncutRes.message = "잘못된 레벨 올리기 대상입니다.";
                            }
                        } else {
                            uncutRes = UncutGemRuntime::LevelUp(player, *spec, target, *g_dataPack);
                            if (uncutRes.ok) {
                                uncutRes.message = std::format("{}을(를) {}레벨로 올렸습니다.",
                                    DisplayGemName(uncutRes.diagnostics.targetGemId), uncutRes.resultingLevel);
                            }
                        }
                    }
                    if (uncutRes.ok) {
                        SaveLoad::SyncStateToStatEngine();
                        (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                        ProxySpellRuntime::SyncProxySpellsFromState();
                    }
                    if (uncutRes.message.empty()) {
                        uncutRes.message = "미가공 젬을 쓰지 못했습니다.";
                    }
                    if (testResult) {
                        *testResult = { uncutRes.ok, uncutRes.message };
                    }
                    PushToastToJs(uncutRes.ok, uncutRes.message);
                    PushPanelStateToJs();
                    return;
                }

                // 3~5단계 패시브 트리 변경 및 주얼 소켓 명령 분기
                if (op.starts_with("tree")) {
                    if (!g_treeData || !g_treeData->IsLoaded()) {
                        PushToastToJs(false, "패시브 트리 데이터가 로드되지 않았습니다.");
                        return;
                    }
                    if (g_treeData->Generation() == 1 &&
                        (op == "treeRefundNode" || op == "treeRefundAll" || op == "treeSetAttribute") &&
                        (player->IsInCombat() || MapDeviceRuntime::IsActiveMapRun())) {
                        PushToastToJs(false, "전투나 지도 회차를 마친 뒤 회수하거나 능력치를 변경할 수 있습니다.");
                        PushPanelStateToJs();
                        return;
                    }
                    // 5단계 주얼 소켓 장착·탈착 및 주얼 반환 포함 노드/전체 회수는 CraftingRuntime으로 위임(결정 105·164)
                    const auto rebuildTreeStats = []() {
                        auto* charms = ModState::AllowsGameplay() ? Gen1CharmRuntime::System() : nullptr;
                        const auto unlocked = charms ? charms->UnlockedSlots() : 0;
                        (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                        const auto snapshot = g_statEngine->GetSnapshot();
                        if (g_treeData && g_treeData->UsesChoiceRules()) {
                            if (!snapshot || !Core::SandDisk::FromSnapshot(*snapshot)) SandDiskRuntime::Reset();
                            if (!snapshot || !Core::BladePillarRules::FromSnapshot(*snapshot)) BladePillarRuntime::Reset();
                            if (!snapshot || !Core::BloodLossRules::FromSnapshot(*snapshot)) BloodLossRuntime::Reset();
                            RunicWardRuntime::Refresh();
                            BreachRuntime::Refresh();
                            (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                            AilmentRuntime::RefreshChoiceEffects(snapshot.get());
                            if (!snapshot || !snapshot->passiveAilments.HasAbundance()) PassiveRuntime::DiscardOverflow();
                        }
                        if (charms && snapshot) {
                            charms->SetPassives(snapshot->passiveAilments);
                            if (charms->UnlockedSlots() != unlocked) EquipmentSync::RefreshFromPlayerNow();
                        }
                    };
                    if (op == "treeSocketJewel") {
                        std::int64_t nidVal = 0, baseFormVal = 0, uidVal = 0;
                        CraftActionResult jRes;
                        if (!ReadBoundedInt(cmd, "nodeId", 1, 0xFFFFFFFFLL, nidVal) ||
                            !ReadBoundedInt(cmd, "baseFormId", 1, 0xFFFFFFFFLL, baseFormVal) ||
                            !ReadBoundedInt(cmd, "uniqueId", 0, 0xFFFFLL, uidVal)) {
                            jRes = { false, "잘못된 주얼 장착 요청입니다." };
                        } else {
                            jRes = CraftingRuntime::SocketPassiveJewel(
                                static_cast<std::uint32_t>(nidVal),
                                static_cast<RE::FormID>(baseFormVal),
                                static_cast<std::uint16_t>(uidVal));
                            rebuildTreeStats();
                        }
                        PushToastToJs(jRes.ok, jRes.message);
                        PushPanelStateToJs();
                        return;
                    }
                    if (op == "treeUnsocketJewel") {
                        std::int64_t nidVal = 0;
                        CraftActionResult jRes;
                        if (!ReadBoundedInt(cmd, "nodeId", 1, 0xFFFFFFFFLL, nidVal)) {
                            jRes = { false, "잘못된 주얼 회수 요청입니다." };
                        } else {
                            jRes = CraftingRuntime::UnsocketPassiveJewel(static_cast<std::uint32_t>(nidVal));
                            rebuildTreeStats();
                        }
                        PushToastToJs(jRes.ok, jRes.message);
                        PushPanelStateToJs();
                        return;
                    }
                    if (op == "treeRefundNode") {
                        std::int64_t nidVal = 0, expectedCost = 0;
                        Core::PassiveTreeOpResult treeRes;
                        if (!ReadBoundedInt(cmd, "nodeId", 1, 0xFFFFFFFFLL, nidVal)) {
                            treeRes = { false, "잘못된 노드 번호입니다.", 0, 0 };
                        } else if (!ReadBoundedInt(cmd, "expectedRegretCost", 0, 0xFFFFFFFFLL, expectedCost)) {
                            treeRes = { false, "노드 회수 비용을 다시 확인해 주세요." };
                        } else {
                            const auto nodeId = static_cast<std::uint32_t>(nidVal);
                            const auto state = SaveLoad::GetStateCopy();
                            const auto dependents = Core::PassiveTree::RefundDependents(*g_treeData, state.tree, nodeId);
                            if (!dependents.empty()) {
                                treeRes.message = "이 노드가 해금한 패시브를 먼저 회수해야 합니다.";
                                for (const auto id : dependents) {
                                    treeRes.message += " #" + std::to_string(id);
                                }
                            } else {
                                treeRes = CraftingRuntime::RefundPassiveNodeWithRegret(
                                    nodeId, nullptr, static_cast<std::uint32_t>(expectedCost));
                                if (treeRes.ok) {
                                    rebuildTreeStats();
                                    if (AutoTest::IsChoiceTrial()) AutoTest::OnChoiceTrialUpdate(true);
                                }
                            }
                        }
                        PushToastToJs(treeRes.ok, treeRes.message);
                        PushPanelStateToJs();
                        return;
                    }
                    if (op == "treeRefundAll") {
                        const auto scope = cmd.find("ascendancyOnly");
                        std::int64_t expectedCost = 0;
                        Core::PassiveTreeOpResult treeRes;
                        if (scope == cmd.end() || !scope->is_boolean() ||
                            !ReadBoundedInt(cmd, "expectedRegretCost", 0, 0xFFFFFFFFLL, expectedCost)) {
                            treeRes.message = "회수 범위와 비용을 다시 확인해 주세요.";
                        } else {
                            const bool ascOnly = scope->get<bool>();
                            treeRes = CraftingRuntime::RefundAllPassivesWithRegret(
                                ascOnly, static_cast<std::uint32_t>(expectedCost));
                            if (treeRes.ok) rebuildTreeStats();
                        }
                        PushToastToJs(treeRes.ok, treeRes.message);
                        PushPanelStateToJs();
                        return;
                    }

                    Core::PassiveTreeOpResult treeRes;
                    // 잠금 계층 + 원자성 준수(결정 118, 검수 C2/M4):
                    // 사본에서 먼저 검증·연산 → 필요 후회의 오브 차감 성공 확인 → 성공 시에만 g_state 커밋
                    SaveLoad::RunSerializedTransaction([&]() {
                        const auto availOrbs = static_cast<std::uint32_t>(std::max<std::int32_t>(
                            0, CraftingRuntime::CountCurrency(player, Core::CurrencyKind::Regret)));
                        PersistentState working = SaveLoad::GetStateCopy();
                        if (op == "treeSelectClass") {
                            if (const auto id = cmd.find("classContentId"); id != cmd.end()) {
                                if (!id->is_string()) {
                                    treeRes = { false, "잘못된 클래스 ID입니다." };
                                    return;
                                }
                                treeRes = Core::PassiveTree::SelectClass(
                                    *g_treeData, working.tree, id->get_ref<const std::string&>());
                            } else {
                                std::int64_t clsVal = -1;
                                if (!ReadBoundedInt(cmd, "classId", 0,
                                    static_cast<std::int64_t>(g_treeData->Classes().size()) - 1, clsVal)) {
                                    treeRes = { false, "잘못된 클래스 번호입니다." };
                                    return;
                                }
                                treeRes = Core::PassiveTree::SelectClass(
                                    *g_treeData, working.tree, static_cast<std::uint8_t>(clsVal));
                            }
                            if (treeRes.ok) {
                                if (const auto* cls = g_treeData->FindClass(working.tree.classId)) {
                                    working.className = cls->name;
                                }
                            }
                        } else if (op == "treeSelectAscendancy") {
                            const std::string ascId = cmd.contains("ascendancyId") && cmd["ascendancyId"].is_string()
                                ? cmd["ascendancyId"].get<std::string>() : "";
                            treeRes = Core::PassiveTree::SelectAscendancy(*g_treeData, working.tree, ascId, *g_config);
                        } else if (op == "treeClearAscendancy") {
                            treeRes = Core::PassiveTree::ClearAscendancy(*g_treeData, working.tree);
                        } else if (op == "treeToggleGrantedSkill") {
                            std::int64_t parent = 0, effect = 0;
                            const bool valid = ReadBoundedInt(cmd, "nodeId", 1, 0xFFFFFFFFLL, parent) &&
                                ReadBoundedInt(cmd, "effectId", 1, 0xFFFFFFFFLL, effect) &&
                                cmd.contains("expectedEnabled") && cmd.at("expectedEnabled").is_boolean() &&
                                cmd.contains("enabled") && cmd.at("enabled").is_boolean();
                            const bool ok = valid && Core::SetGrantedSkillEnabled(*g_treeData, working.tree,
                                working.exileLevel, { static_cast<std::uint32_t>(parent), static_cast<std::uint32_t>(effect) },
                                cmd.at("expectedEnabled").get<bool>(), cmd.at("enabled").get<bool>());
                            treeRes = { ok, ok ? "전직 스킬의 사용 상태를 변경했습니다." :
                                "전직 스킬의 출처 또는 사용 상태가 달라졌습니다." };
                        } else if (op == "treeAllocatePath") {
                            std::vector<std::uint32_t> nodes;
                            if (!cmd.contains("nodes") || !cmd["nodes"].is_array() || cmd["nodes"].size() > 256) {
                                treeRes = { false, "잘못된 패시브 경로입니다." };
                                return;
                            }
                            for (const auto& value : cmd["nodes"]) {
                                if (!value.is_number_unsigned() || value.get<std::uint64_t>() == 0 ||
                                    value.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
                                    treeRes = { false, "잘못된 패시브 노드 번호입니다." };
                                    return;
                                }
                                nodes.push_back(value.get<std::uint32_t>());
                            }
                            std::unordered_map<std::uint32_t, std::uint32_t> attributeChoices;
                            if (const auto choices = cmd.find("attributeChoices"); choices != cmd.end()) {
                                if (!choices->is_array() || choices->size() > nodes.size()) {
                                    treeRes = { false, "잘못된 능력치 선택 요청입니다." };
                                    return;
                                }
                                for (const auto& choice : *choices) {
                                    std::int64_t nodeId = 0, optionId = 0;
                                    if (!ReadBoundedInt(choice, "nodeId", 1, 0xFFFFFFFFLL, nodeId) ||
                                        !ReadBoundedInt(choice, "optionId", 1, 0xFFFFFFFFLL, optionId) ||
                                        std::ranges::find(nodes, static_cast<std::uint32_t>(nodeId)) == nodes.end() ||
                                        !attributeChoices.emplace(static_cast<std::uint32_t>(nodeId),
                                            static_cast<std::uint32_t>(optionId)).second) {
                                        treeRes = { false, "잘못된 능력치 선택 요청입니다." };
                                        return;
                                    }
                                }
                            }
                            std::unordered_map<std::uint32_t, std::uint32_t> effects;
                            if (const auto choices = cmd.find("choices"); choices != cmd.end()) {
                                if (!choices->is_array() || choices->size() > nodes.size()) {
                                    treeRes = { false, "잘못된 전직 선택 요청입니다." };
                                    return;
                                }
                                for (const auto& choice : *choices) {
                                    std::int64_t nodeId = 0, effectId = 0;
                                    if (!choice.is_object() || !ReadBoundedInt(choice, "nodeId", 1, 0xFFFFFFFFLL, nodeId) ||
                                        !ReadBoundedInt(choice, "effectId", 1, 0xFFFFFFFFLL, effectId) ||
                                        !effects.emplace(static_cast<std::uint32_t>(nodeId),
                                            static_cast<std::uint32_t>(effectId)).second) {
                                        treeRes = { false, "선택한 전직 효과가 중복되거나 잘못되었습니다." };
                                        return;
                                    }
                                }
                            }
                            treeRes = Core::PassiveTree::AllocatePath(
                                *g_treeData, working.tree, nodes, working.exileLevel, *g_config,
                                working.atlas.completedTierMask, attributeChoices, effects);
                        } else if (op == "treeSetAttribute") {
                            std::int64_t nodeId = 0, optionId = 0, expectedCost = 0;
                            if (!ReadBoundedInt(cmd, "nodeId", 1, 0xFFFFFFFFLL, nodeId) ||
                                !ReadBoundedInt(cmd, "optionId", 1, 0xFFFFFFFFLL, optionId) ||
                                !ReadBoundedInt(cmd, "expectedRegretCost", 0, 1, expectedCost)) {
                                treeRes = { false, "잘못된 능력치 변경 요청입니다." };
                                return;
                            }
                            treeRes = Core::PassiveTree::ChangeAttribute(*g_treeData, working.tree,
                                static_cast<std::uint32_t>(nodeId), static_cast<std::uint32_t>(optionId), working.exileLevel, *g_config, availOrbs);
                            if (treeRes.ok && expectedCost != treeRes.regretOrbsConsumed) {
                                treeRes = { false, "능력치 변경 비용이 달라졌습니다. 다시 확인해 주세요." };
                            }
                        } else if (op == "treeSelectMastery") {
                            std::int64_t mNodeVal = 0;
                            std::int64_t effVal = 0;
                            if (!ReadBoundedInt(cmd, "masteryNodeId", 1, 0xFFFFFFFFLL, mNodeVal) ||
                                !ReadBoundedInt(cmd, "effectId", 1, 0xFFFFFFFFLL, effVal)) {
                                treeRes = { false, "잘못된 마스터리 요청입니다.", 0, 0 };
                                return;
                            }
                            treeRes = Core::PassiveTree::SelectMastery(
                                *g_treeData, working.tree,
                                static_cast<std::uint32_t>(mNodeVal),
                                static_cast<std::uint32_t>(effVal),
                                working.exileLevel, *g_config, availOrbs, working.atlas.completedTierMask);
                        } else {
                            treeRes = { false, "지원하지 않는 패시브 트리 명령입니다.", 0, 0 };
                            return;
                        }

                        if (!treeRes.ok) {
                            return;
                        }
                        if (treeRes.regretOrbsConsumed > 0 &&
                            !CraftingRuntime::ConsumeCurrency(
                                player, Core::CurrencyKind::Regret, static_cast<std::int32_t>(treeRes.regretOrbsConsumed))) {
                            treeRes = { false, "후회의 오브 차감에 실패해 변경을 취소했습니다.", 0, 0 };
                            return;
                        }
                        const auto avail = Core::PassiveTree::ComputeAvailableNormalPoints(
                            *g_treeData, working.tree, working.exileLevel, *g_config, working.atlas.completedTierMask);
                        const auto nextUnalloc = static_cast<std::uint32_t>(std::max<std::int32_t>(0, avail));
                        // C-30: 상태 전체 덮어쓰기 대신 트리 관련 필드만 병합해 동시 변경 유실을 차단한다.
                        SaveLoad::UpdateState([&](PersistentState& cur) {
                            cur.tree = working.tree;
                            cur.className = working.className;
                            cur.unallocatedPassivePoints = nextUnalloc;
                        });
                    });

                    if (treeRes.ok) {
                        SaveLoad::SyncStateToStatEngine();
                        rebuildTreeStats();
                        if (op == "treeAllocatePath" && AutoTest::IsChoiceTrial()) AutoTest::OnChoiceTrialUpdate(false);
                    }
                    PushToastToJs(treeRes.ok, treeRes.message);
                    PushPanelStateToJs();
                    return;
                }

                // 4단계 장비·제작 탭 명령 분기(결정 157, 158, 160)
                if (op.starts_with("gear")) {
                    if (!Core::AllowsGearCommand(Core::ActiveContentFeatures(), op)) {
                        g_gearGateRejections.fetch_add(1, std::memory_order_relaxed);
                        PushToastToJs(false, "이 장비·제작 기능은 아직 열리지 않았습니다.");
                        PushPanelStateToJs();
                        return;
                    }
                    g_gearGatePasses.fetch_add(1, std::memory_order_relaxed);
                    if (!g_itemData || !g_itemData->IsLoaded()) {
                        PushToastToJs(false, "아이템 데이터가 로드되지 않았습니다.");
                        return;
                    }
                    CraftActionResult craftRes;
                    if (op == "gearIdentifyJewel") {
                        std::int64_t id = 0;
                        craftRes = ReadBoundedInt(cmd, "baseFormId", 1, 0xFFFFFFFFLL, id)
                            ? CraftingRuntime::IdentifyJewel(static_cast<RE::FormID>(id))
                            : CraftActionResult{ false, "잘못된 주얼 폼입니다." };
                    } else if (op == "gearIdentifyToken") {
                        std::int64_t tierVal = 0;
                        std::int64_t slotGroupVal = 0;
                        std::int64_t rarityVal = 0;
                        if (!ReadBoundedInt(cmd, "tier", 1, 5, tierVal) ||
                            !ReadBoundedInt(cmd, "slotGroup", 0, static_cast<std::int64_t>(Core::kDroppableTokenSlotGroupCount - 1), slotGroupVal)) {
                            craftRes = { false, "잘못된 봉인 토큰 정보입니다." };
                        } else {
                            Core::ItemRarity rar = Core::ItemRarity::Magic;
                            bool rarOk = false;
                            if (ReadBoundedInt(cmd, "rarityCode", 1, 2, rarityVal)) {
                                rar = static_cast<Core::ItemRarity>(rarityVal);
                                rarOk = true;
                            } else if (cmd.contains("rarity") && cmd["rarity"].is_string()) {
                                const auto rs = cmd["rarity"].get<std::string>();
                                if (rs == "magic") {
                                    rar = Core::ItemRarity::Magic;
                                    rarOk = true;
                                } else if (rs == "rare") {
                                    rar = Core::ItemRarity::Rare;
                                    rarOk = true;
                                }
                            }
                            if (!rarOk) {
                                craftRes = { false, "잘못된 봉인 토큰 희귀도입니다." };
                            } else {
                                craftRes = CraftingRuntime::IdentifyToken(
                                    static_cast<std::uint8_t>(tierVal),
                                    rar,
                                    static_cast<Core::TokenSlotGroup>(slotGroupVal));
                            }
                        }
                    } else if (op == "gearApplyOrb") {
                        std::int64_t orbVal = -1;
                        std::int64_t baseFormVal = 0;
                        std::int64_t uidVal = 0;
                        const bool preferEquipped = cmd.contains("preferEquipped") &&
                            cmd["preferEquipped"].is_boolean() && cmd["preferEquipped"].get<bool>();
                        if (!ReadBoundedInt(cmd, "orbKind", 0, static_cast<std::int64_t>(Core::kCurrencyKindCount - 1), orbVal) ||
                            !ReadBoundedInt(cmd, "baseFormId", 1, 0xFFFFFFFFLL, baseFormVal) ||
                            !ReadBoundedInt(cmd, "uniqueId", 0, 0xFFFFLL, uidVal)) {
                            craftRes = { false, "잘못된 오브 제작 요청입니다." };
                        } else {
                            craftRes = CraftingRuntime::ApplyOrbToItem(
                                static_cast<Core::CurrencyKind>(orbVal),
                                static_cast<RE::FormID>(baseFormVal),
                                static_cast<std::uint16_t>(uidVal),
                                preferEquipped);
                        }
                    } else if (op == "gearApplyJeweller") {
                        std::int64_t slotVal = -1;
                        std::uint64_t spellInstId = 0;
                        bool spellIdValid = true;
                        if (cmd.contains("triggeredSpellInstanceId")) {
                            if (cmd["triggeredSpellInstanceId"].is_number_unsigned()) {
                                spellInstId = cmd["triggeredSpellInstanceId"].get<std::uint64_t>();
                            } else {
                                spellIdValid = false;
                            }
                        }
                        if (!spellIdValid ||
                            !ReadBoundedInt(cmd, "slotIndex", 0, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), slotVal)) {
                            craftRes = { false, "잘못된 젬 소켓 확장 요청입니다." };
                        } else {
                            craftRes = CraftingRuntime::ApplyJewellerToGem(
                                static_cast<std::uint8_t>(slotVal),
                                spellInstId);
                        }
                    } else if (op == "gearApplyGen1Currency" || op == "gearApplyGen1Jeweller") {
                        // P5-3: 세대 1 화폐·쥬얼러. preview면 판정만 하고 바꾸지 않는다(결과 종류 미리 보기).
                        const bool preview = cmd.contains("preview") && cmd["preview"].is_boolean() && cmd["preview"].get<bool>();
                        const bool idOk = cmd.contains("currencyId") && cmd["currencyId"].is_string() &&
                            cmd["currencyId"].get_ref<const std::string&>().size() <= Core::kMaxGen1ContentIdBytes;
                        const std::string currencyId = idOk ? cmd["currencyId"].get<std::string>() : std::string{};
                        if (op == "gearApplyGen1Currency") {
                            std::int64_t baseFormVal = 0;
                            std::int64_t uidVal = 0;
                            std::int64_t slotVal = -1;
                            const bool preferEquipped = cmd.contains("preferEquipped") &&
                                cmd["preferEquipped"].is_boolean() && cmd["preferEquipped"].get<bool>();
                            if (!idOk || !ReadBoundedInt(cmd, "baseFormId", 1, 0xFFFFFFFFLL, baseFormVal) ||
                                !ReadBoundedInt(cmd, "uniqueId", 0, 0xFFFFLL, uidVal) ||
                                (cmd.contains("slotIndex") && !ReadBoundedInt(cmd, "slotIndex", 0,
                                    static_cast<std::int64_t>(Core::kEquipSlotCount - 1), slotVal))) {
                                craftRes = { false, "잘못된 화폐 사용 요청입니다." };
                            } else {
                                const auto baseFormId = static_cast<RE::FormID>(baseFormVal);
                                std::optional<Core::EquipSlot> equippedSlot;
                                if (slotVal >= 0) equippedSlot = static_cast<Core::EquipSlot>(slotVal);
                                // 장비 표는 왼손에만 든 지팡이를 주무기로 표시한다. 선택된 폼의 실제 손을 넘긴다.
                                if (uidVal == 0 && equippedSlot == Core::EquipSlot::MainHand) {
                                    RE::FormID leftFormId = 0;
                                    const auto left = EquipmentSync::ClassifyHeldWeapon(player, true, &leftFormId);
                                    const auto right = EquipmentSync::ClassifyHeldWeapon(player, false);
                                    if (leftFormId == baseFormId &&
                                        Core::GetGen1HandLayout(right.kind, left.kind, false).leftWeaponSlot == Core::EquipSlot::MainHand) {
                                        equippedSlot = Core::EquipSlot::OffHand;
                                    }
                                }
                                craftRes = CraftingRuntime::ApplyGen1CurrencyToItem(currencyId,
                                    baseFormId, static_cast<std::uint16_t>(uidVal),
                                    preferEquipped ? Core::UntrackedCraftingPool::Worn : Core::UntrackedCraftingPool::Bag,
                                    preview, equippedSlot);
                            }
                        } else {
                            std::int64_t slotVal = -1;
                            std::int64_t bagUidVal = 0;
                            std::uint64_t childId = 0;
                            bool childOk = true;
                            if (cmd.contains("childInstanceId")) {
                                childOk = cmd["childInstanceId"].is_number_unsigned();
                                childId = childOk ? cmd["childInstanceId"].get<std::uint64_t>() : 0;
                            }
                            if (!idOk || !childOk ||
                                !ReadBoundedInt(cmd, "slotIndex", -1, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), slotVal) ||
                                !ReadBoundedInt(cmd, "bagUniqueId", 0, 0xFFFFLL, bagUidVal) ||
                                (slotVal < 0) == (bagUidVal == 0)) {
                                craftRes = { false, "잘못된 쥬얼러 오브 요청입니다." };
                            } else {
                                const Core::InventoryItemKey bagKey = bagUidVal > 0
                                    ? Core::InventoryItemKey{ player->GetFormID(), static_cast<std::uint16_t>(bagUidVal) }
                                    : Core::InventoryItemKey{};
                                craftRes = CraftingRuntime::ApplyGen1JewellerToGem(currencyId,
                                    static_cast<std::uint8_t>(std::max<std::int64_t>(0, slotVal)), childId, bagKey, preview);
                            }
                        }
                        if (testResult && op == "gearApplyGen1Currency") {
                            *testResult = { craftRes.ok, craftRes.message };
                        }
                        if (preview) {
                            // 미리 보기는 상태를 바꾸지 않으므로 알림만 보내고(장비 탭이 행에 붙임) 패널 자료는 다시 보내지 않는다.
                            toastContext.extra["preview"] = true;
                            PushToastToJs(craftRes.ok, craftRes.message);
                            return;
                        }
                    } else if (op == "gearIdentifyUnique") {
                        // C-19: 사용자 JS 명령 경로에서는 시험용 forcedUniqueId 지정을 허용하지 않는다.
                        craftRes = CraftingRuntime::IdentifyUniqueToken("");
                    } else if (op == "gearEquipRing2") {
                        std::int64_t baseFormVal = 0, uidVal = 0;
                        if (!ReadBoundedInt(cmd, "baseFormId", 1, 0xFFFFFFFFLL, baseFormVal) ||
                            !ReadBoundedInt(cmd, "uniqueId", 0, 0xFFFFLL, uidVal)) {
                            craftRes = { false, "잘못된 반지2 장착 요청입니다." };
                        } else {
                            craftRes = CraftingRuntime::EquipVirtualRing2(
                                static_cast<RE::FormID>(baseFormVal), static_cast<std::uint16_t>(uidVal));
                        }
                    } else if (op == "gearUnequipRing2") {
                        craftRes = CraftingRuntime::UnequipVirtualRing2();
                    } else if (op == "gearEquipBelt") {
                        std::int64_t baseFormVal = 0, uidVal = 0;
                        if (!ReadBoundedInt(cmd, "baseFormId", 1, 0xFFFFFFFFLL, baseFormVal) ||
                            !ReadBoundedInt(cmd, "uniqueId", 0, 0xFFFFLL, uidVal)) {
                            craftRes = { false, "잘못된 허리띠 장착 요청입니다." };
                        } else {
                            craftRes = CraftingRuntime::EquipVirtualBelt(
                                static_cast<RE::FormID>(baseFormVal), static_cast<std::uint16_t>(uidVal));
                        }
                    } else if (op == "gearUnequipBelt") {
                        craftRes = CraftingRuntime::UnequipVirtualBelt();
                    } else if (op == "gearEquipGen1Charm" || op == "gearUnequipGen1Charm") {
                        std::int64_t slotIndex = -1;
                        const bool equip = op == "gearEquipGen1Charm";
                        const bool validId = cmd.contains("charmId") && cmd["charmId"].is_string() &&
                            cmd["charmId"].get_ref<const std::string&>().size() <= Core::kMaxGen1ContentIdBytes;
                        if (!ReadBoundedInt(cmd, "slotIndex", 0, Core::kMaxGen1CharmSlots - 1, slotIndex) ||
                            (equip && !validId)) {
                            craftRes = { false, "잘못된 호신부 칸 요청입니다." };
                        } else if (equip) {
                            craftRes = CraftingRuntime::EquipGen1Charm(static_cast<std::uint8_t>(slotIndex),
                                cmd["charmId"].get_ref<const std::string&>());
                        } else {
                            craftRes = CraftingRuntime::UnequipGen1Charm(static_cast<std::uint8_t>(slotIndex));
                        }
                    } else if (op == "gearEquipCharm") {
                        std::int64_t slotIdxVal = -1, kindVal = -1;
                        if (!ReadBoundedInt(cmd, "slotIndex", 0, static_cast<std::int64_t>(Core::kMaxCharmSlots - 1), slotIdxVal) ||
                            !ReadBoundedInt(cmd, "charmKind", 0, static_cast<std::int64_t>(Core::kCharmKindCount - 1), kindVal)) {
                            craftRes = { false, "잘못된 참 장착 요청입니다." };
                        } else {
                            craftRes = CraftingRuntime::EquipCharm(
                                static_cast<std::uint8_t>(slotIdxVal), static_cast<Core::CharmKind>(kindVal));
                        }
                    } else if (op == "gearUnequipCharm") {
                        std::int64_t slotIdxVal = -1;
                        if (!ReadBoundedInt(cmd, "slotIndex", 0, static_cast<std::int64_t>(Core::kMaxCharmSlots - 1), slotIdxVal)) {
                            craftRes = { false, "잘못된 참 회수 요청입니다." };
                        } else {
                            craftRes = CraftingRuntime::UnequipCharm(static_cast<std::uint8_t>(slotIdxVal));
                        }
                    } else {
                        craftRes = { false, "지원하지 않는 장비·제작 명령입니다." };
                    }

                    // 감정·첫 화폐로 생기거나 고유 번호를 받은 아이템을 UI가 정확히 고를 수 있게 식별자를 함께 보낸다.
                    if (craftRes.ok && (op == "gearIdentifyJewel" || op == "gearIdentifyToken" || op == "gearIdentifyUnique" || op == "gearApplyGen1Currency") &&
                        craftRes.resultBaseFormId != 0 &&
                        craftRes.resultKey.uniqueId != 0) {
                        toastContext.extra["createdBaseFormId"] = craftRes.resultBaseFormId;
                        toastContext.extra["createdUniqueId"] = craftRes.resultKey.uniqueId;
                    }
                    PushToastToJs(craftRes.ok, craftRes.message);
                    PushPanelStateToJs();
                    return;
                }

                // 6단계(결정 166): 지도 장치·4차 결투장·안전 제거 탭 명령 분기
                if (op.starts_with("map")) {
                    if (MapDeviceRuntime::GetActiveRunId() != mapRunId) {
                        PushToastToJs(false, "지도 회차가 바뀌었습니다. 다시 시도하세요.");
                        PushPanelStateToJs();
                        return;
                    }
                    MapActionResult mapRes{};
                    bool closeOnSuccess = false;
                    if (op == "mapOpen") {
                        std::int64_t baseFormVal = 0;
                        std::int64_t ownerVal = 0;
                        std::int64_t uidVal = 0;
                        if (!ReadBoundedInt(cmd, "baseFormId", 1, 0xFFFFFFFFLL, baseFormVal) ||
                            !ReadBoundedInt(cmd, "ownerFormId", 0, 0xFFFFFFFFLL, ownerVal) ||
                            !ReadBoundedInt(cmd, "uniqueId", 0, 0xFFFFLL, uidVal)) {
                            mapRes = { false, "잘못된 지도 개방 요청입니다." };
                        } else {
                            const Core::InventoryItemKey mKey{
                                static_cast<std::uint32_t>(ownerVal),
                                static_cast<std::uint16_t>(uidVal)
                            };
                            mapRes = MapDeviceRuntime::OpenNormalMap(
                                player, mKey, static_cast<RE::FormID>(baseFormVal));
                            closeOnSuccess = true;
                        }
                    } else if (op == "mapOpenArena4") {
                        mapRes = MapDeviceRuntime::OpenArena4(player);
                        closeOnSuccess = true;
                    } else if (op == "mapReenter") {
                        mapRes = MapDeviceRuntime::ReenterActiveMap(player);
                        closeOnSuccess = true;
                    } else if (op == "mapReturnPortal") {
                        mapRes = MapDeviceRuntime::ReturnPortal(player);
                        closeOnSuccess = true;
                    } else if (op == "mapAbandon") {
                        mapRes = MapDeviceRuntime::AbandonActiveMap(player);
                        closeOnSuccess = MapDeviceRuntime::GetTravelStatus(player).kind == Core::MapTravelKind::Abandon;
                    } else if (op == "mapSafeEscape") {
                        mapRes = MapDeviceRuntime::SafeEscape(player);
                        closeOnSuccess = true;
                    } else if (op == "mapSafeUninstall") {
                        mapRes = MapDeviceRuntime::RunSafeUninstallCleanup(player);
                    } else {
                        mapRes = { false, "지원하지 않는 지도 장치 명령입니다." };
                    }

                    PushToastToJs(mapRes.ok, mapRes.message);
                    if (mapRes.ok && closeOnSuccess) {
                        // 패널이 토스트와 함께 닫히므로 요청 접수도 HUD로 남긴다. 도착 확정은 별도 HUD 메시지다.
                        RE::SendHUDMessage::ShowHUDMessage(mapRes.message.c_str());
                        UiBridge::ClosePanelOnMainThread();
                    } else {
                        PushPanelStateToJs();
                    }
                    return;
                }

                Core::GemTransactionResult txRes;
                bool inputOnly = false;  // 입력 배정만 바꿨으면 젬 칸·주문 동기화를 다시 하지 않는다
                // 결정 137(마)(ㅁ): 주 갱신 한 틱 안에서 코세이브 저장과 직렬화해 원자적으로 젬 거래 수행
                SaveLoad::RunSerializedTransaction([&]() {
                    PersistentState st = SaveLoad::GetStateCopy();
                    PlayerGemAdapter adapter(player);

                    // P4b-4 R1: 입력 배정은 젬을 옮기지 않고 어느 칸이 그 입력을 맡는지만 바꾼다(결정 274·277).
                    if (op == "assignInput" || op == "clearInput") {
                        const std::string inputName = cmd.contains("input") && cmd["input"].is_string()
                            ? cmd["input"].get<std::string>() : "";
                        const auto input = inputName == "normalAttack" ? std::optional(Core::SkillInputSlot::NormalAttack)
                            : inputName == "bowRelease" ? std::optional(Core::SkillInputSlot::BowRelease)
                            : inputName == "powerAttack" ? std::optional(Core::SkillInputSlot::PowerAttack)
                            : inputName == "comboLeft" ? std::optional(Core::SkillInputSlot::ComboLeft)
                            : inputName == "comboRight" ? std::optional(Core::SkillInputSlot::ComboRight) : std::nullopt;
                        std::int64_t inputSlot = -1;
                        if (SaveLoad::WorldGemGeneration() != 1 || !input ||
                            (op == "assignInput" &&
                                !ReadBoundedInt(cmd, "slot", 0, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), inputSlot))) {
                            txRes = { false, "잘못된 입력 배정 요청입니다.", std::nullopt };
                            return;
                        }
                        Core::InputAssignmentResult assigned{ true, {} };
                        SaveLoad::UpdateState([&](PersistentState& cur) {
                            if (op == "assignInput") {
                                assigned = Core::AssignInput(cur.inputAssignments, cur.slots, *input,
                                    static_cast<std::size_t>(inputSlot), {}, g_dataPack);
                            } else {
                                (void)Core::UnassignInput(cur.inputAssignments, *input);
                            }
                        });
                        const std::string label = inputName == "bowRelease" ? "활·석궁 발사" : inputName == "powerAttack" ? "강공격"
                            : inputName == "comboLeft" ? "포효 키 + 왼손 공격" : inputName == "comboRight" ? "포효 키 + 오른손 공격" : "일반 공격";
                        txRes = { assigned.ok, !assigned.ok
                            ? std::format("{} 배정 실패: {}", label, assigned.reason)
                            : op == "assignInput" && Core::IsComboInput(*input)
                                ? std::format("{}: {}", label, ProxySpellRuntime::GemName(st.slots[static_cast<std::size_t>(inputSlot)].gem.gemId))
                            : op == "assignInput" ? std::format("{}을(를) 칸 {}에 배정했습니다.", label, inputSlot + 1)
                                                  : Core::IsComboInput(*input) ? std::format("{}을(를) 비웠습니다.", label)
                                                  : std::format("{} 배정을 자동으로 돌렸습니다.", label), std::nullopt };
                        inputOnly = true;
                        return;
                    }

                    std::int64_t slotVal = -1;
                    if (!ReadBoundedInt(cmd, "slot", 0, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), slotVal)) {
                        txRes = { false, "잘못된 스킬 칸 번호입니다.", std::nullopt };
                        return;
                    }
                    const auto slot = static_cast<std::uint8_t>(slotVal);

                    auto readItemKey = [&]() -> Core::InventoryItemKey {
                        std::int64_t ownerVal = 0;
                        std::int64_t uidVal = 0;
                        const bool okOwner = ReadBoundedInt(cmd, "ownerFormId", 0, 0xFFFFFFFFLL, ownerVal);
                        const bool okUid = ReadBoundedInt(cmd, "uniqueId", 0, 0xFFFFLL, uidVal);
                        if (!okOwner || !okUid) {
                            return Core::InventoryItemKey{};
                        }
                        return Core::InventoryItemKey{
                            static_cast<std::uint32_t>(ownerVal),
                            static_cast<std::uint16_t>(uidVal)
                        };
                    };

                    const auto gemGeneration = SaveLoad::WorldGemGeneration();
                    const auto defaultSockets = Core::GemTransaction::DefaultStarterSockets(
                        gemGeneration, g_config->starterSockets);

                    if (op == "setBowSupports") {
                        std::int64_t selection = 0;
                        if (!reqId || !g_queue || gemGeneration != 1 ||
                            !ReadBoundedInt(cmd, "selection", 0, 3, selection) ||
                            !cmd.contains("revision") || !cmd["revision"].is_string()) {
                            txRes = { false, "잘못된 활 보조 요청입니다.", {} };
                            return;
                        }
                        const auto stats = g_statEngine->GetSnapshot();
                        if (!stats || stats->gemGeneration != 1) {
                            txRes = { false, "활 능력치를 불러온 뒤 다시 시도하세요.", {} };
                            return;
                        }
                        const auto bag = BowBag(GemInventory::ListPlayerGems(player));
                        txRes = Core::ApplyBowSupports(st.slots, slot, st.nextGemInstanceId, bag, *g_dataPack,
                            g_config->enforceGemRequirements ? stats.get() : nullptr, g_queue->CurrentGeneration(),
                            cmd["revision"].get_ref<const std::string&>(), static_cast<unsigned>(selection), adapter);
                    } else if (op == "equip") {
                        const std::string gemId = cmd.contains("gemId") && cmd["gemId"].is_string() ? cmd["gemId"].get<std::string>() : "";
                        txRes = Core::GemTransaction::EquipSkillGem(
                            st.slots, st.nextGemInstanceId, slot, readItemKey(), gemId, defaultSockets,
                            *g_dataPack, adapter, gemGeneration);
                    } else if (op == "bindNativeSpell") {
                        const std::string bindingId = cmd.contains("bindingId") && cmd["bindingId"].is_string()
                            ? cmd["bindingId"].get<std::string>() : "";
                        if (gemGeneration < 1) {
                            txRes = { false, "스카이림 주문 연동은 세대 1 세계에서만 사용할 수 있습니다.", std::nullopt };
                        } else if (!Core::ParseSpellBindingId(bindingId) ||
                                   !NativeSpellRuntime::CanPlayerBindNativeSpell(player, bindingId)) {
                            txRes = { false, "연결할 수 있는 보유 스카이림 주문을 찾을 수 없습니다.", std::nullopt };
                        } else {
                            txRes = Core::GemTransaction::BindNativeSkill(
                                st.slots, st.nextGemInstanceId, slot, bindingId, defaultSockets, adapter);
                        }
                    } else if (op == "bindNativeAttack") {
                        const std::string bindingId = cmd.contains("bindingId") && cmd["bindingId"].is_string()
                            ? cmd["bindingId"].get<std::string>() : "";
                        txRes = Core::GemTransaction::BindNativeAttack(
                            st.slots, st.nextGemInstanceId, slot, bindingId, defaultSockets, adapter, gemGeneration);
                    } else if (op == "bindNativeSpellInMeta") {
                        // P4b-3(결정 299·301·305): 메타 젬 빈 소켓에 익힌 원본 주문을 연결한다. 인벤토리는 건드리지 않고,
                        // 메타 켜기·입력 배정은 그대로 둔다. 해제는 unsocket(실물 반환 없음, F0).
                        const std::string bindingId = cmd.contains("bindingId") && cmd["bindingId"].is_string()
                            ? cmd["bindingId"].get<std::string>() : "";
                        std::optional<Core::NativeSpellDescriptor> desc;
                        if (gemGeneration < 1) {
                            txRes = { false, "스카이림 원본 주문은 세대 1 세계에서만 메타 젬에 담을 수 있습니다.", std::nullopt };
                        } else if (!Core::ParseSpellBindingId(bindingId) ||
                                   !NativeSpellRuntime::CanPlayerBindNativeSpell(player, bindingId)) {
                            txRes = { false, "연결할 수 있는 보유 스카이림 주문을 찾을 수 없습니다.", std::nullopt };
                        } else if (desc = NativeSpellRuntime::DescribeBindingId(bindingId); !desc) {
                            txRes = { false, "로드 순서에서 스카이림 주문을 찾을 수 없습니다.", std::nullopt };
                        } else {
                            txRes = Core::GemTransaction::BindNativeSpellDescriptorInMeta(
                                st.slots, st.nextGemInstanceId, slot, *desc, *g_dataPack, gemGeneration);
                        }
                    } else if (op == "unequip") {
                        txRes = Core::GemTransaction::UnequipSkillGem(st.slots, slot, adapter);
                    } else if (op == "socket") {
                        std::int64_t spellIdx = -1;
                        (void)ReadBoundedInt(cmd, "spellIdx", -1, 16, spellIdx);
                        const std::string gemId = cmd.contains("gemId") && cmd["gemId"].is_string() ? cmd["gemId"].get<std::string>() : "";
                        std::unordered_set<std::string> nativeTargetTypes;
                        const std::unordered_set<std::string>* nativeTargetPtr = nullptr;
                        if (gemGeneration >= 1 && st.slots[slot].occupied && Core::IsNativeSpellId(st.slots[slot].gem.gemId)) {
                            const auto desc = NativeSpellRuntime::DescribeBindingId(st.slots[slot].gem.gemId);
                            if (!desc) {
                                txRes = { false, "연결된 스카이림 주문을 찾을 수 없어 보조를 꽂을 수 없습니다.", std::nullopt };
                                return;
                            }
                            nativeTargetTypes = Core::InferNativeSpellSkillTypes(*desc);
                            nativeTargetPtr = &nativeTargetTypes;
                        }
                        txRes = Core::GemTransaction::SocketSubGem(
                            st.slots, st.nextGemInstanceId, slot, static_cast<std::int32_t>(spellIdx),
                            readItemKey(), gemId, defaultSockets, *g_dataPack, adapter, gemGeneration, {}, nativeTargetPtr,
                            gemGeneration >= 1 ? NativeMetaChildTypesLookup() : Core::NativeSpellTypesLookup{});
                    } else if (op == "unsocket") {
                        std::int64_t spellIdx = -1;
                        std::int64_t socketIdx = 0;
                        (void)ReadBoundedInt(cmd, "spellIdx", -1, 16, spellIdx);
                        if (!ReadBoundedInt(cmd, "socketIdx", 0, 16, socketIdx)) {
                            txRes = { false, "잘못된 소켓 번호입니다.", std::nullopt };
                            return;
                        }
                        std::int64_t gemInstance = 0;
                        (void)ReadBoundedInt(cmd, "gemInstanceId", 0, std::numeric_limits<std::int64_t>::max(), gemInstance);
                        txRes = Core::GemTransaction::UnsocketSubGem(
                            st.slots, slot, static_cast<std::int32_t>(spellIdx), static_cast<std::size_t>(socketIdx), adapter, gemGeneration,
                            static_cast<std::uint64_t>(gemInstance));
                    } else if (op == "link") {
                        if (gemGeneration != 0) {
                            txRes = { false, "세대 1 메타 젬은 공격 칸에 연결할 수 없습니다.", std::nullopt };
                        } else {
                            std::int64_t atkSlot = -1;
                            if (!ReadBoundedInt(cmd, "attackSlot", -1, static_cast<std::int64_t>(Core::kSkillSlotCount - 1), atkSlot)) {
                                txRes = { false, "잘못된 연결 공격 칸입니다.", std::nullopt };
                                return;
                            }
                            txRes = Core::GemTransaction::LinkTriggerAttack(
                                st.slots, slot, static_cast<std::int8_t>(atkSlot), *g_dataPack, gemGeneration);
                        }
                    } else {
                        txRes = { false, "지원하지 않는 UI 명령입니다.", std::nullopt };
                    }

                    if (txRes.ok) {
                        SaveLoad::UpdateState([&](PersistentState& cur) {
                            cur.slots = st.slots;
                            cur.nextGemInstanceId = std::max(cur.nextGemInstanceId, st.nextGemInstanceId);
                            // 검수 M8: 스킬 칸 교체·탈착 시 이전 오라 토글 비트를 정리해 새 오라 자동 ON을 방지
                            if (op == "equip" || op == "unequip" || op == "bindNativeSpell" || op == "bindNativeAttack") {
                                cur.activeAuraMask &= static_cast<std::uint16_t>(~(1u << slot));
                                // 계획 4.7: 칸에서 젬을 빼거나 바꾸면 그 칸의 입력 배정을 푼다(결정 274).
                                if (const auto cleared = Core::SaveRecord::ClearInputAssignmentsForSlot(cur, slot); cleared > 0) {
                                    SKSE::log::info("UiBridge: cleared {} skill input assignment(s) for slot {} after {}.",
                                        cleared, slot, op);
                                }
                            }
                        });
                    } else if (txRes.partialSlotMutation || st.nextGemInstanceId > 0) {
                        // C-6 + 검수: 롤백 시 단조 증가 ID 보존, 네이티브 슬롯 다중 보조 반환이 부분 실패한 경우
                        // 이미 인벤토리에 반환된 보조 젬이 슬롯 사본에서 제거된 상태를 저장해 복제를 막는다.
                        SaveLoad::UpdateState([&](PersistentState& cur) {
                            if (txRes.partialSlotMutation) {
                                cur.slots = st.slots;
                                if (!cur.slots[slot].occupied) {
                                    cur.activeAuraMask &= static_cast<std::uint16_t>(~(1u << slot));
                                    (void)Core::SaveRecord::ClearInputAssignmentsForSlot(cur, slot);
                                }
                            }
                            cur.nextGemInstanceId = std::max(cur.nextGemInstanceId, st.nextGemInstanceId);
                        });
                    }
                });

                if (!inputOnly && (txRes.ok || txRes.partialSlotMutation)) {
                    SaveLoad::SyncStateToStatEngine();
                    (void)g_statEngine->RebuildIfDirty(*g_dataPack, *g_config);
                    ProxySpellRuntime::SyncProxySpellsFromState();
                    NativeSpellRuntime::SyncBoundSpells();
                }
                if (testResult) {
                    *testResult = { txRes.ok, txRes.message };
                }
                PushToastToJs(txRes.ok, txRes.message);
                PushPanelStateToJs();
            } catch (const std::exception& e) {
                SKSE::log::warn("UiBridge: JS command handling failed: {}", e.what());
            }
        }

        void OnJsCommand(const char* argument)
        {
            if (!ModState::AllowsGameplay() || !argument || !g_queue) {
                return;
            }
            const auto generation = g_queue->CurrentGeneration();
            std::string raw(argument);
            const auto mapRunId = MapDeviceRuntime::GetActiveRunId();
            g_queue->EnqueueForGeneration(generation, [raw = std::move(raw), mapRunId]() {
                ExecuteCommandOnMainThread(raw, mapRunId);
            });
        }

        // Magelight 이벤트 콜백: 스레드가 정해지지 않았으므로 원자 플래그만 세운다(처리는 Tick).
        void OnHostDomReady(UiHost::View view)
        {
            if (view == UiHost::View::Panel) {
                g_lastProcessedReqId.store(0, std::memory_order_release);
                g_panelDomReady.store(true, std::memory_order_release);
                g_panelReloaded.store(true, std::memory_order_release);
            } else if (view == UiHost::View::Hud) {
                g_hudDomReady.store(true, std::memory_order_release);
                g_hudReloaded.store(true, std::memory_order_release);
            }
        }

        void OnHostUiModeExited()
        {
            g_hostUiModeExited.store(true, std::memory_order_release);
        }

        void OnHostUiModeRefused()
        {
            g_hostUiModeRefused.store(true, std::memory_order_release);
        }

        void EnsureViewCreated(bool forceNow)
        {
            if (ViewUsable()) {
                return;
            }
            const auto now = Clock::now();
            if (!forceNow && g_hasTriedCreate && (now - g_lastCreateAttempt < kViewRetryCooldown)) {
                return;
            }
            g_hasTriedCreate = true;
            g_lastCreateAttempt = now;
            if (UiHost::RenderDead()) {
                return;
            }

            UiHost::Callbacks callbacks{};
            callbacks.onDomReady = &OnHostDomReady;
            callbacks.onCommand = &OnJsCommand;
            callbacks.onTooltipReply = &SkyUiTooltip::OnPageReply;
            callbacks.onTooltipResize = &SkyUiTooltip::OnDisplayResized;
            callbacks.onUiModeExited = &OnHostUiModeExited;
            callbacks.onUiModeRefused = &OnHostUiModeRefused;
            if (UiHost::Acquire(callbacks) != UiHost::AcquireStatus::Ready) {
                return;
            }
            if (!UiHost::ViewUsable(UiHost::View::Panel)) {
                g_uiBuildMismatch = false;
                g_panelDomReady.store(false, std::memory_order_release);
                g_lastProcessedReqId.store(0, std::memory_order_release);
                g_panelViewShown = false;
            }
            if (!UiHost::ViewUsable(UiHost::View::Hud)) {
                g_hudDomReady.store(false, std::memory_order_release);
                g_hudShown.store(false, std::memory_order_release);
            }
            const auto panelPage = UiHost::ResolvePagePath(AutoTest::IsChoiceTrial() && g_treeData &&
                g_treeData->UsesChoiceRules() ? L"index-choices.html" : L"index.html");
            const auto hudPage = UiHost::ResolvePagePath(L"hud.html");
            if (panelPage.empty() || hudPage.empty() || !UiHost::CreateViews(panelPage, hudPage)) {
                SKSE::log::error("UiBridge: Magelight view creation failed; will retry.");
            }
            SkyUiTooltip::EnsureView();
        }

        // 호스트가 없거나 낮아 패널을 열 수 없을 때의 안내. 없을 때와 낮을 때를 나눠 알린다.
        void ShowHostMissingMessage()
        {
            const auto status = UiHost::Status();
            std::string text;
            if (status == UiHost::AcquireStatus::TooOld) {
                text = std::format("[" POE_MOD_TITLE "] Magelight UI {} 판은 지원하지 않습니다. {} 이상으로 올린 뒤 게임을 다시 시작해 주세요.",
                    UiHost::HostVersion(), UiHost::MinHostVersionText());
            } else if (status == UiHost::AcquireStatus::Absent) {
                text = std::format("[" POE_MOD_TITLE "] Magelight UI {} 이상이 필요합니다. 설치한 뒤 게임을 다시 시작해 주세요.",
                    UiHost::MinHostVersionText());
            } else if (UiHost::RenderDead()) {
                text = "[" POE_MOD_TITLE "] Magelight UI가 그리기 오류로 이번 세션의 화면을 껐습니다. 게임을 다시 시작해 주세요(Magelight.log 참고).";
            } else {
                text = "[" POE_MOD_TITLE "] Magelight UI에 화면을 등록하지 못했습니다. SKSE 로그(SkyrimPoE.log, Magelight.log)를 확인해 주세요.";
            }
            RE::SendHUDMessage::ShowHUDMessage(text.c_str());
        }

        // layout이면 탭 대신 화면 배치를 띄운다(결정 556). 저장하거나 취소하면 패널째 닫힌다.
        void OpenPanelOnMainThread(std::uint8_t targetTab, bool layout)
        {
            if (g_panelOpen.load(std::memory_order_acquire)) {
                SwitchTabOnMainThread(targetTab);
                return;
            }
            if (!IsInGameplay() || IsOtherBlockingMenuOpen()) {
                return;
            }
            EnsureViewCreated(true);
            if (UiHost::Status() != UiHost::AcquireStatus::Ready || UiHost::RenderDead()) {
                ShowHostMissingMessage();
                return;
            }
            if (UiHost::ViewUsable(UiHost::View::Panel) && UiHost::PageLoadFailed(UiHost::View::Panel)) {
                RE::SendHUDMessage::ShowHUDMessage(
                    "[" POE_MOD_TITLE "] 패널 화면 파일을 불러오지 못했습니다. 모드 설치(Data/Magelight/SkyrimPoE)와 Magelight.log를 확인해 주세요.");
                return;
            }
            if (!UiHost::ViewUsable(UiHost::View::Panel) || !g_panelDomReady.load(std::memory_order_acquire)) {
                // Magelight는 숨긴 뷰를 차례로 불러온다. 보이면 바로 불러오므로 지금 보인다(패널이 닫힌 채면 페이지는
                // 비어 있어 아무것도 그리지 않고, Tick이 다시 숨긴다).
                if (UiHost::ViewUsable(UiHost::View::Panel) && !g_panelViewShown) {
                    UiHost::Show(UiHost::View::Panel, true);
                    g_panelViewShown = true;
                }
                RE::SendHUDMessage::ShowHUDMessage("[" POE_MOD_TITLE "] UI 화면을 불러오는 중입니다. 잠시 후 다시 눌러 주세요.");
                return;
            }

            // 결정 137(바): 다른 모드의 화면이 UI 모드를 쥐고 있으면 열지 않는다.
            if (UiHost::OtherUiModeActive()) {
                SKSE::log::info("UiBridge: another Magelight view holds UI mode; panel open skipped.");
                return;
            }

            (void)InstallDeferredInputHook();

            // 결정 311: 패널 뷰는 열린 동안만 보인다(숨기면 페이지가 멈춰 쉰다).
            if (!g_panelViewShown) {
                UiHost::Show(UiHost::View::Panel, true);
                g_panelViewShown = true;
            }

            // 결정 61, 137(바): 게임을 멈추는 UI 모드를 요청한다. 거절되면 열림으로 바꾸지 않는다.
            // 요청은 호스트가 다음 게임 스레드 작업에서 실행하므로, 들어가기 전에 거절되면 Tick이 되돌린다.
            // 앞 패널의 늦은 플래그는 요청 전에 지운다(요청 뒤에 지우면 이 요청의 거절까지 지울 수 있다).
            g_hostUiModeExited.store(false, std::memory_order_release);
            g_hostUiModeRefused.store(false, std::memory_order_release);
            const auto request = UiHost::RequestUiMode();
            if (request != UiHost::UiModeRequest::Queued) {
                UiHost::Show(UiHost::View::Panel, false);
                g_panelViewShown = false;
                if (request == UiHost::UiModeRequest::Busy) {
                    RE::SendHUDMessage::ShowHUDMessage("[" POE_MOD_TITLE "] 다른 모드의 화면이 열려 있어 패널을 열 수 없습니다.");
                }
                return;
            }

            g_acquiredFocus = true;
            g_activeTab.store(targetTab, std::memory_order_release);
            g_searchFocused.store(false, std::memory_order_release);
            g_panelOpen.store(true, std::memory_order_release);
            GearPictures::ResendAll();
            // 결정 263: 새 게임·일반 로드 뒤 미뤄 둔 시작 젬 보충을 패널을 처음 열 때 한다(패널 상태에 바로 보이게 먼저).
            (void)SaveLoad::GrantPendingStarterOnPanelOpen();
            // 화면 배치는 자리 자료가 있어야 그리므로 상태를 먼저 보낸다.
            if (layout) {
                PushPanelStateToJs();
            }
            const std::string openArg = json{ { "tab", std::string(TabNameFromId(targetTab)) }, { "layout", layout } }.dump();
            UiHost::Call(UiHost::View::Panel, kJsOnPanelOpen, openArg.c_str());
            if (!layout) {
                PushPanelStateToJs();
            }
        }
    }

    bool UiBridge::Install(
        Core::CommandQueue* queue,
        Core::StatEngine* statEngine,
        Core::EnergyShieldPool* esPool,
        const Core::DataPack* dataPack,
        const Core::PassiveTreeData* treeData,
        const Core::ItemData* itemData,
        const Core::Config* config,
        Core::SkillSystem* skillSystem,
        Core::CharmSystem* charmSystem,
        const Core::Gen1ItemPack* gen1Items)
    {
        if (g_installed) {
            return true;
        }
        g_queue = queue;
        g_statEngine = statEngine;
        g_esPool = esPool;
        g_dataPack = dataPack;
        g_treeData = treeData;
        g_itemData = itemData;
        g_gen1Items = gen1Items;
        g_config = config;
        g_skillSystem = skillSystem;
        g_charmSystem = charmSystem;

        LoadLangNames();
        if (config) SkyUiTooltip::Install(*config);
        GearPictures::Install();
        EnsureViewCreated(true);

        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink(&PreHookInputSink::Get());
        }
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&OtherMenuCloseSink::Get());
        }

        // 코세이브 OnRevert 콜백에서는 원자 플래그만 세워 메인 스레드에서 안전하게 정리한다(결정 119).
        SaveLoad::AddRevertCallback([]() {
            g_needCloseOnMain.store(true, std::memory_order_release);
            g_needResetOnMain.store(true, std::memory_order_release);
        });

        g_installed = true;
        SKSE::log::info("UiBridge: initialized (magelight={}, panelView={}, hudView={}, langGems={}).",
            UiHost::HostVersion(), UiHost::ViewIdForLog(UiHost::View::Panel), UiHost::ViewIdForLog(UiHost::View::Hud),
            g_gemDisplayNames.size());
        return true;
    }

    void UiBridge::ClosePanelOnMainThread()
    {
        // 검수 C1: g_panelOpen 확인 전에 검색 포커스를 먼저 내린다.
        g_searchFocused.store(false, std::memory_order_release);
        g_needCloseOnMain.store(false, std::memory_order_release);
        if (!g_panelOpen.exchange(false, std::memory_order_acq_rel)) {
            return;
        }
        // 결정 311: 패널이 열린 동안에는 Magelight가 게임의 키보드 읽기를 막아 뗌(Up)이 오지 않으므로, 열기 직전에
        // 숨긴 키가 남으면 닫은 뒤 그 키의 다음 입력을 삼킨다. 닫을 때 비운다.
        g_hiddenKeys.reset();
        // 결정 137(바): 실제로 요청한 UI 모드만 놓는다(들어가기 전이면 요청을 거둔다).
        if (g_acquiredFocus) {
            UiHost::ReleaseUiMode();
        }
        if (UiHost::ViewUsable(UiHost::View::Panel)) {
            // 결정 120·311: 패널 뷰만 숨긴다. HUD 뷰는 Tick이 다시 보인다(U8).
            UiHost::Call(UiHost::View::Panel, kJsOnPanelClose, "");
            UiHost::Show(UiHost::View::Panel, false);
        }
        g_panelViewShown = false;
        g_acquiredFocus = false;
        GearPictures::Tick(false);
    }

    namespace
    {
        void HideHudOnMainThread()
        {
            if (g_hudShown.load(std::memory_order_acquire)) {
                UiHost::Show(UiHost::View::Hud, false);
                g_hudShown.store(false, std::memory_order_release);
            }
        }
    }

    void UiBridge::SuspendHudOnMainThread()
    {
        ClosePanelOnMainThread();
        g_hiddenKeys.reset();
        HideHudOnMainThread();
    }

    void UiBridge::Tick(RE::Main* main)
    {
        if (!g_installed || !g_config) {
            return;
        }

        if (g_needResetOnMain.exchange(false, std::memory_order_acq_rel)) {
            g_searchFocused.store(false, std::memory_order_release);
            g_lastHud = CachedHud{};
            ++g_hudSession;
            g_lastProcessedReqId.store(0, std::memory_order_release);
            g_hiddenKeys.reset();
        }

        // 결정 186: TrueHUD 특수 바를 쓰는 중이면 소유자 확인·안전 제거 해제·적 ES 표 갱신(소유하지 않으면 아무것도 안 함)
        TrueHudBridge::TickMainThread();

        // 창 전환(Alt+Tab 등 gameActive == false) 시 키 추적 테이블·텍스트 입력을 비우고 패널을 닫는다(결정 120).
        if (main && !main->gameActive) {
            SkyUiTooltip::Suspend();
            g_searchFocused.store(false, std::memory_order_release);
            g_hiddenKeys.reset();
            if (g_panelOpen.load(std::memory_order_acquire)) {
                ClosePanelOnMainThread();
            }
            return;
        }

        // 결정 311: Magelight가 UI 모드를 거절했거나 다른 길(Esc 대신 PageUp, 불러오기 경계, 렌더 중단)로 끝냈으면 패널을 닫는다.
        // 우리가 닫으며 보낸 해제의 끝남 이벤트는 패널이 이미 닫혀 있어 아무 일도 하지 않는다. 다시 연 직후에 늦게 온
        // 끝남 이벤트는 새 요청이 아직 들어가는 중이거나 이 뷰가 UI 모드를 쥐고 있으므로 거른다.
        if (g_hostUiModeRefused.exchange(false, std::memory_order_acq_rel) && g_panelOpen.load(std::memory_order_acquire) &&
            !UiHost::UiModeEntryPending() && !UiHost::ViewHoldsUiMode()) {
            ClosePanelOnMainThread();
            RE::SendHUDMessage::ShowHUDMessage("[" POE_MOD_TITLE "] 패널을 열지 못했습니다. 잠시 후 다시 눌러 주세요.");
        }
        if (g_hostUiModeExited.exchange(false, std::memory_order_acq_rel) && g_panelOpen.load(std::memory_order_acquire) &&
            !UiHost::UiModeEntryPending() && !UiHost::ViewHoldsUiMode()) {
            ClosePanelOnMainThread();
        }

        const bool inGameplay = IsInGameplay();

        if (!inGameplay) {
            g_searchFocused.store(false, std::memory_order_release);
            g_hiddenKeys.reset();
            ClosePanelOnMainThread();
        } else if (g_needCloseOnMain.exchange(false, std::memory_order_acq_rel)) {
            // 다른 메뉴 열림으로 닫는다(키 추적표는 ClosePanelOnMainThread가 비움, 결정 311).
            ClosePanelOnMainThread();
        }
        // 안전망: 패널은 닫혔는데 이 뷰가 UI 모드를 쥐고 남았으면 놓는다(검토 지적, 게임이 멈춘 채 커서만 남는 것을 막음).
        if (!g_panelOpen.load(std::memory_order_acquire)) {
            (void)UiHost::ReleaseStrayUiMode();
        }

        // 결정 556: 설정 메뉴에서 "화면 배치 열기"를 누르고 그 메뉴가 닫혔으면 연다.
        if (SettingsMenu::TakeLayoutRequest() && !g_panelOpen.load(std::memory_order_acquire)) {
            OpenPanelOnMainThread(kTabSkills, true);
        }

        // 빠진 뷰는 다시 만들되, 남은 뷰의 일은 계속한다(HUD가 없어도 열린 패널은 실시간 갱신을 받는다).
        if (!ViewUsable() && inGameplay) {
            EnsureViewCreated(false);
        }
        const bool panelOpen = g_panelOpen.load(std::memory_order_acquire);
        const bool panelReady = UiHost::ViewUsable(UiHost::View::Panel) && g_panelDomReady.load(std::memory_order_acquire);
        // 첫 불러오기를 앞당기려고 보인 패널 뷰는 준비되거나 불러오기에 실패하면 다시 숨긴다(패널이 닫힌 채일 때).
        if (!panelOpen && g_panelViewShown && (panelReady || UiHost::PageLoadFailed(UiHost::View::Panel))) {
            UiHost::Show(UiHost::View::Panel, false);
            g_panelViewShown = false;
        }
        // 패널 페이지가 다시 준비되면(Magelight가 메모리 부족으로 내렸다 다시 불러온 경우) 열림 상태와 자료를 다시 보낸다.
        if (g_panelReloaded.exchange(false, std::memory_order_acq_rel) && panelOpen) {
            const std::string openArg = json{ { "tab", std::string(TabNameFromId(g_activeTab.load(std::memory_order_acquire))) } }.dump();
            UiHost::Call(UiHost::View::Panel, kJsOnPanelOpen, openArg.c_str());
            PushPanelStateToJs();
            GearPictures::ResendAll();
        }
        const bool gearOpen = panelOpen && panelReady && Core::ActiveContentGeneration() >= 1 &&
            g_activeTab.load(std::memory_order_acquire) == kTabGear;
        GearPictures::Tick(gearOpen);
        if (gearOpen) {
            if (const auto update = GearPictures::TakeUpdate()) {
                UiHost::Call(UiHost::View::Panel, kJsUpdateGearPictures, update->c_str());
            }
        }
        if (panelOpen && panelReady) {
            if (g_activeTab.load(std::memory_order_acquire) == kTabMaps &&
                g_panelMapTravel != MapDeviceRuntime::GetTravelStatus(RE::PlayerCharacter::GetSingleton())) {
                PushPanelStateToJs();
            }
            if (g_activeTab.load(std::memory_order_acquire) == kTabSkills) {
                PushSkillRuntimeIfChanged();
            }
        }

        SkyUiTooltip::Tick(main);
        if (!UiHost::ViewUsable(UiHost::View::Hud) || !g_hudDomReady.load(std::memory_order_acquire)) {
            return;
        }
        if (g_hudReloaded.exchange(false, std::memory_order_acq_rel)) {
            g_lastHud.valid = false;
            g_lastEnemyEs.valid = false;
            g_sentHudSettings.reset();
        }
        // U8(결정 308·311): 패널이 열린 동안과 메인 메뉴·로딩·바닐라 전체화면 메뉴 중에는 HUD 뷰를 숨긴다.
        const bool showHud = inGameplay && !panelOpen && !IsOtherBlockingMenuOpen();
        if (!showHud) {
            HideHudOnMainThread();
            return;
        }
        if (!g_hudShown.load(std::memory_order_acquire)) {
            UiHost::Show(UiHost::View::Hud, true);
            g_hudShown.store(true, std::memory_order_release);
            g_lastHud.valid = false;
            g_lastEnemyEs.valid = false;
        }

        if (auto settings = UserSettingsStore::Get(); settings != g_sentHudSettings) {
            UiHost::Call(UiHost::View::Hud, kJsSetHudLayout, HudLayoutPayload().dump().c_str());
            g_sentHudSettings = std::move(settings);
        }
        PushEnemyEsIfChanged(panelOpen);

        // HUD 값 변경 시에만 C++ -> JS 푸시(프레임 유휴 비용 0 유지)
        const auto es = g_esPool ? g_esPool->Snapshot() : Core::EnergyShieldState{};
        const auto state = SaveLoad::GetStateCopy();
        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto guardSnap = g_skillSystem ? g_skillSystem->GuardSnapshot() : Core::GuardShieldSnapshot{};
        const int esCur = static_cast<int>(std::llround(es.current));
        const int esMax = static_cast<int>(std::llround(es.max));
        const auto reqXp = Core::KillTracker::RequiredXpForNextExileLevel(state.exileLevel, *g_config);
        const std::int32_t availPts = (g_treeData && g_treeData->IsLoaded())
            ? std::max<std::int32_t>(0, Core::PassiveTree::ComputeAvailableNormalPoints(
                  *g_treeData, state.tree, state.exileLevel, *g_config, state.atlas.completedTierMask))
            : static_cast<std::int32_t>(state.unallocatedPassivePoints);
        const std::uint32_t spiritRes = snap ? snap->reservedSpirit : 0u;
        const std::uint32_t spiritMax = snap ? snap->maxSpirit : g_config->spiritBase;
        const int guardCur = guardSnap.active ? static_cast<int>(std::llround(guardSnap.currentShieldSkyrim)) : 0;
        const int guardMax = guardSnap.active ? static_cast<int>(std::llround(guardSnap.maxShieldSkyrim)) : 0;
        const std::size_t hhStacks = MonsterRuntime::ActiveHeadhunterStackCount();
        const auto charges = snap ? snap->charges : Core::PerCharge<std::uint8_t>{};
        const auto infusions = InfusionRuntime::Counts();
        // 결정 362: 참이 꺼진 패키지는 HUD에 참 칸을 보내지 않는다(열린 칸 0, 빈 목록). 변화 감지 값도 같이 비운다.
        const bool charmsEnabled = Core::ActiveContentFeatures().charms;
        std::uint8_t charmUnlocked = (charmsEnabled && g_charmSystem) ? g_charmSystem->UnlockedSlots() : 0u;
        const auto charmBonuses = (charmsEnabled && g_charmSystem) ? g_charmSystem->ComputeActiveBonuses() : Core::CharmActiveBonuses{};
        const auto charmSlots = g_charmSystem ? g_charmSystem->Slots() : state.charmSlots;
        std::array<int, Core::kMaxCharmSlots> charmCharges{ -1, -1, -1 };
        std::array<int, Core::kMaxCharmSlots> charmKinds{ -1, -1, -1 };
        std::vector<Core::Gen1CharmSystem::ActiveEffect> charmEffects;
        // HUD 칩 배열은 세대 0·1 칸 수가 같다고 본다(같은 charmCharges·charmKinds 배열을 씀).
        static_assert(Core::kMaxGen1CharmSlots == Core::kMaxCharmSlots);
        std::optional<std::array<Core::Gen1CharmSystem::SlotView, Core::kMaxGen1CharmSlots>> gen1CharmViews;
        for (std::size_t ci = 0; charmsEnabled && ci < Core::kMaxCharmSlots; ++ci) {
            if (charmSlots[ci].occupied) {
                charmCharges[ci] = static_cast<int>(std::llround(charmSlots[ci].charges));
                charmKinds[ci] = static_cast<int>(charmSlots[ci].kind);
            }
        }
        if (const auto* system = Gen1CharmRuntime::System(); charmsEnabled && system && g_gen1Items) {
            gen1CharmViews = system->SlotViews();
            for (std::size_t i = 0; i < gen1CharmViews->size(); ++i) {
                const auto& slot = (*gen1CharmViews)[i];
                if (!slot.unlocked) {
                    continue;
                }
                ++charmUnlocked;
                const auto& forms = Core::ItemForms::kCharmForms;
                const auto form = std::ranges::find(forms, slot.charmId, &Core::ItemForms::ItemForm::contentId);
                if (form != forms.end()) {
                    charmKinds[i] = static_cast<int>(form - forms.begin());
                }
                // 소수 충전(예: 39.5)을 올림하면 발동 가능해 보이므로 내림한다.
                charmCharges[i] = static_cast<int>(std::floor(slot.charges));
            }
            charmEffects = system->ActiveEffects();
            // 남은 시간은 초 단위로 올려 1초에 한 번만 보낸다.
            for (auto& effect : charmEffects) effect.remainingSec = std::ceil(effect.remainingSec);
        }

        const auto activeMapHud = MapDeviceRuntime::GetActiveMapStateCopy();
        const bool mapActive = activeMapHud.active;
        const bool mapIsArena4 = activeMapHud.active && activeMapHud.isArena4;
        const bool mapInCell = MapDeviceRuntime::IsPlayerInActiveMapCell();
        const bool mapBossKilled = activeMapHud.active && activeMapHud.bossKilled;
        const bool mapArena4Unlocked = mapIsArena4 &&
            (state.tree.ascendancyMilestonesBitmask & Core::kArena4MilestoneBit) != 0u;
        const std::uint8_t mapTier = activeMapHud.active ? activeMapHud.tier : 0u;
        const bool usesRevives = Core::ActiveContentGeneration() == 1;
        const bool mapFailed = usesRevives && mapActive && activeMapHud.failed;
        const bool mapExternalDeath = usesRevives && mapActive && g_config && !std::atomic_ref(g_config->mapDeathInterceptEnabled).load();
        const std::uint8_t mapRemaining = usesRevives ? activeMapHud.revivesRemaining : activeMapHud.portalsRemaining;
        const std::uint8_t mapArenaPhase = activeMapHud.active ? activeMapHud.arenaPhase : 1u;
        const std::uint32_t mapAreaLevel = activeMapHud.active
            ? (activeMapHud.isArena4 ? Core::kArena4MonsterLevel : Core::MapSystem::MonsterLevelForTier(activeMapHud.tier))
            : 0u;

        const auto bow = SaveLoad::WorldGemGeneration() != 1
            ? Core::BowShotReport{} : BowCombatRuntime::LatestReport();
        if (!g_lastHud.valid ||
            g_lastHud.bow != bow ||
            g_lastHud.esCurrent != esCur ||
            g_lastHud.esMax != esMax ||
            g_lastHud.exileLevel != state.exileLevel ||
            g_lastHud.exileXp != state.exileXp ||
            g_lastHud.exileReqXp != reqXp ||
            g_lastHud.unallocatedPts != availPts ||
            g_lastHud.spiritReserved != spiritRes ||
            g_lastHud.spiritMax != spiritMax ||
            g_lastHud.guardShield != guardCur ||
            g_lastHud.guardMax != guardMax ||
            g_lastHud.hhStacks != hhStacks ||
            g_lastHud.charges != charges ||
            g_lastHud.infusions != infusions ||
            g_lastHud.charmUnlocked != charmUnlocked ||
            g_lastHud.charmActiveMask != charmBonuses.activeMask ||
            g_lastHud.charmCharges != charmCharges ||
            g_lastHud.charmKinds != charmKinds ||
            g_lastHud.charmEffects != charmEffects ||
            g_lastHud.mapActive != mapActive ||
            g_lastHud.mapIsArena4 != mapIsArena4 ||
            g_lastHud.mapInCell != mapInCell ||
            g_lastHud.mapBossKilled != mapBossKilled || g_lastHud.mapFailed != mapFailed ||
            g_lastHud.mapExternalDeath != mapExternalDeath ||
            g_lastHud.mapArena4Unlocked != mapArena4Unlocked ||
            g_lastHud.mapTier != mapTier ||
            g_lastHud.mapPortalsRem != mapRemaining ||
            g_lastHud.mapArenaPhase != mapArenaPhase ||
            g_lastHud.mapAreaLevel != mapAreaLevel) {
            g_lastHud.valid = true;
            g_lastHud.bow = bow;
            g_lastHud.esCurrent = esCur;
            g_lastHud.esMax = esMax;
            g_lastHud.exileLevel = state.exileLevel;
            g_lastHud.exileXp = state.exileXp;
            g_lastHud.exileReqXp = reqXp;
            g_lastHud.unallocatedPts = availPts;
            g_lastHud.spiritReserved = spiritRes;
            g_lastHud.spiritMax = spiritMax;
            g_lastHud.guardShield = guardCur;
            g_lastHud.guardMax = guardMax;
            g_lastHud.hhStacks = hhStacks;
            g_lastHud.charges = charges;
            g_lastHud.infusions = infusions;
            g_lastHud.charmUnlocked = charmUnlocked;
            g_lastHud.charmActiveMask = charmBonuses.activeMask;
            g_lastHud.charmCharges = charmCharges;
            g_lastHud.charmKinds = charmKinds;
            g_lastHud.charmEffects = charmEffects;
            g_lastHud.mapActive = mapActive;
            g_lastHud.mapIsArena4 = mapIsArena4;
            g_lastHud.mapInCell = mapInCell;
            g_lastHud.mapBossKilled = mapBossKilled;
            g_lastHud.mapFailed = mapFailed;
            g_lastHud.mapExternalDeath = mapExternalDeath;
            g_lastHud.mapArena4Unlocked = mapArena4Unlocked;
            g_lastHud.mapTier = mapTier;
            g_lastHud.mapPortalsRem = mapRemaining;
            g_lastHud.mapArenaPhase = mapArenaPhase;
            g_lastHud.mapAreaLevel = mapAreaLevel;

            json charmArr = json::array();
            for (std::size_t ci = 0; ci < charmUnlocked && ci < Core::kMaxCharmSlots; ++ci) {
                if (gen1CharmViews) {
                    const auto& slot = (*gen1CharmViews)[ci];
                    const auto* charm = g_gen1Items->FindCharm(slot.charmId);
                    charmArr.push_back({
                        { "occupied", !slot.charmId.empty() },
                        { "kind", charmKinds[ci] },
                        { "charmId", slot.charmId },
                        { "koName", charm ? charm->nameKo.value_or(charm->nameEn) : slot.charmId },
                        { "charges", charmCharges[ci] },
                        { "maxCharges", slot.chargesMax },
                        { "active", slot.remainingSec > 0.0 },
                    });
                    continue;
                }
                const auto& cs = charmSlots[ci];
                const auto* cMeta = (g_itemData && g_itemData->IsLoaded()) ? g_itemData->FindCharm(cs.kind) : nullptr;
                const bool act = cs.occupied &&
                    ((charmBonuses.activeMask & static_cast<std::uint8_t>(1u << static_cast<std::uint8_t>(cs.kind))) != 0);
                charmArr.push_back(json{
                    { "occupied", cs.occupied },
                    { "kind", static_cast<std::uint8_t>(cs.kind) },
                    { "koName", cMeta ? cMeta->koName : std::string("참") },
                    { "charges", charmCharges[ci] < 0 ? 0 : charmCharges[ci] },
                    { "maxCharges", static_cast<int>(Core::CharmSystem::kMaxCharges) },
                    { "active", act }
                });
            }

            // 걸려 있는 효과는 칸이 아니라 효과마다 하나씩 보낸다. 칸에서 뺀 호신부의 효과도 끝날 때까지 남는다.
            json charmEffectArr = json::array();
            for (const auto& effect : charmEffects) {
                const auto* charm = g_gen1Items->FindCharm(effect.charmId);
                charmEffectArr.push_back({
                    { "text", charm ? Gen1CharmEffectText(*charm, effect.value) : effect.charmId },
                    { "secondsLeft", effect.remainingSec },
                });
            }
            for (std::size_t kind = 0; kind < Core::kCharmKindCount; ++kind) {
                if ((charmBonuses.activeMask & (1u << kind)) != 0) {
                    const auto* cMeta = (g_itemData && g_itemData->IsLoaded()) ? g_itemData->FindCharm(static_cast<Core::CharmKind>(kind)) : nullptr;
                    charmEffectArr.push_back({ { "text", cMeta ? cMeta->koName : std::string("참") }, { "secondsLeft", 0 } });
                }
            }

            auto shot = BowReportJson(bow);
            if (!shot.is_null()) {
                shot["id"] = bow.shotId;  // 앞 발사와 결과가 같아도 새 발사로 보이게 한다
            }
            json hud{
                { "bowShot", std::move(shot) },
                { "charmEffects", std::move(charmEffectArr) },
                { "esCurrent", esCur },
                { "esMax", esMax },
                { "exileLevel", state.exileLevel },
                { "exileXp", state.exileXp },
                { "exileReqXp", reqXp },
                { "unallocatedPoints", availPts },
                { "spiritReserved", spiritRes },
                { "spiritMax", spiritMax },
                { "guardShield", guardCur },
                { "guardMax", guardMax },
                { "hhStacks", hhStacks },
                { "charges", charges },
                { "infusions", infusions },
                { "charms", std::move(charmArr) },
                { "mapActive", mapActive },
                { "mapIsArena4", mapIsArena4 },
                { "mapInCell", mapInCell },
                { "mapBossKilled", mapBossKilled },
                { "mapFailed", mapFailed },
                { "mapExternalDeath", mapExternalDeath },
                { "mapArena4Unlocked", mapArena4Unlocked },
                { "mapTier", mapTier },
                { "mapPortalsRemaining", activeMapHud.portalsRemaining },
                { "mapUsesRevives", usesRevives },
                { "mapRevivesRemaining", activeMapHud.revivesRemaining },
                { "mapPortalsTotal", mapIsArena4 ? Core::kArena4MaxPortals : Core::kNormalMapMaxPortals },
                { "mapArenaPhase", mapArenaPhase },
                { "mapAreaLevel", mapAreaLevel },
                { "session", g_hudSession }
            };
            const std::string payload = hud.dump(-1, ' ', false, json::error_handler_t::replace);
            UiHost::Call(UiHost::View::Hud, kJsUpdateHud, payload.c_str());
        }
    }

    Core::EnemyEsView UiBridge::GetLastEnemyEsViewForTest()
    {
        return g_lastEnemyEs.valid ? g_lastEnemyEs.view : Core::EnemyEsView{};
    }

    void UiBridge::EnsureInputHook()
    {
        static bool tried = false;
        if (!std::exchange(tried, true)) (void)InstallDeferredInputHook();
    }

    bool UiBridge::IsPanelOpen() noexcept
    {
        return g_panelOpen.load(std::memory_order_acquire);
    }

    bool UiBridge::IsDomReady() noexcept
    {
        return g_panelDomReady.load(std::memory_order_acquire) && g_hudDomReady.load(std::memory_order_acquire);
    }

    bool UiBridge::IsHudShown() noexcept
    {
        return g_hudShown.load(std::memory_order_acquire);
    }

    bool UiBridge::CanDrawHud() noexcept
    {
        return UiHost::ViewUsable(UiHost::View::Hud);
    }

    bool UiBridge::IsSearchFocused() noexcept
    {
        return g_searchFocused.load(std::memory_order_acquire);
    }

    std::string_view UiBridge::ActiveTab() noexcept
    {
        return TabNameFromId(g_activeTab.load(std::memory_order_acquire));
    }

    std::string UiBridge::GetGemDisplayName(std::string_view gemId)
    {
        return DisplayGemName(std::string(gemId));
    }

    bool UiBridge::TryOpenPanelOnMainThread(std::string_view initialTab)
    {
        OpenPanelOnMainThread(TabIdFromName(initialTab));
        return IsPanelOpen();
    }

    void UiBridge::ExecuteCommandForTestOnMainThread(std::string_view rawJson)
    {
        ExecuteCommandOnMainThread(std::string(rawJson), MapDeviceRuntime::GetActiveRunId());
    }

    void UiBridge::ExecuteCommandForTestOnMainThread(std::string_view rawJson, std::pair<bool, std::string>& result)
    {
        ExecuteCommandOnMainThread(std::string(rawJson), MapDeviceRuntime::GetActiveRunId(), &result);
    }

    std::pair<bool, std::string> UiBridge::ExecuteGemCommandForTestOnMainThread(std::string_view rawJson)
    {
        std::pair<bool, std::string> result;
        ExecuteCommandOnMainThread(std::string(rawJson), MapDeviceRuntime::GetActiveRunId(), &result);
        return result;
    }

    std::string UiBridge::BuildPanelJsonForTestOnMainThread()
    {
        return BuildPanelPayloadJson();
    }

    UiBridge::GateStats UiBridge::GetGateStatsForTest() noexcept
    {
        return {
            g_gearGateRejections.load(std::memory_order_relaxed),
            g_gearGatePasses.load(std::memory_order_relaxed),
        };
    }
}
