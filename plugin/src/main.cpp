#include "PCH.h"

#include "core/CharmSystem.h"
#include "core/CommandQueue.h"
#include "core/Config.h"
#include "core/ContentCheck.h"
#include "core/ContentFeatures.h"
#include "core/RulesPack.h"
#include "core/DataPack.h"
#include "core/EnergyShield.h"
#include "core/EspFormCheck.h"
#include "core/Gen1DropForms.h"
#include "core/Gen1ItemPack.h"
#include "core/ItemData.h"
#include "core/KillTracker.h"
#include "core/PassiveTreeData.h"
#include "core/TreeVersion.h"
#include "core/SkillSystem.h"
#include "core/StatEngine.h"
#include "runtime/Addresses.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/AutoTest.h"
#include "runtime/BlastLight.h"
#include "runtime/BowShotRuntime.h"
#include "runtime/BowCombatRuntime.h"
#include "runtime/CameraShake.h"
#include "runtime/CameraHold.h"
#include "runtime/CastShow.h"
#include "runtime/CombatHooks.h"
#include "runtime/CompanionActors.h"
#include "runtime/CraftingRuntime.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/DeathListener.h"
#include "runtime/EquipmentSync.h"
#include "runtime/Gen1CharmRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/GemInventory.h"
#include "runtime/ItemTracker.h"
#include "runtime/MainUpdateHook.h"
#include "runtime/GridProvider.h"
#include "runtime/SkyUiTooltip.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MapPackRuntime.h"
#include "runtime/ModState.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/ProxySpellRuntime.h"
#include "runtime/SkillCombo.h"
#include "runtime/MetaRuntime.h"
#include "runtime/BuffRuntime.h"
#include "runtime/SandDiskRuntime.h"
#include "runtime/BladePillarRuntime.h"
#include "runtime/SkillBuffRuntime.h"
#include "runtime/ElementalFieldRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/CrushRuntime.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/RallyRuntime.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/SummonLimitRuntime.h"
#include "runtime/MeleeReachRuntime.h"
#include "runtime/BloodLossRuntime.h"
#include "runtime/RunicWardRuntime.h"
#include "runtime/InfusionRuntime.h"
#include "runtime/BreachRuntime.h"
#include "runtime/NativeSpellRuntime.h"
#include "runtime/BodyBend.h"
#include "runtime/BodyLook.h"
#include "runtime/ModelEffects.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"
#include "runtime/SkillCues.h"
#include "runtime/HitImpact.h"
#include "runtime/HitReaction.h"
#include "runtime/TotemWorld.h"
#include "runtime/TotemRuntime.h"
#include "runtime/TrueHudBridge.h"
#include "runtime/UiBridge.h"
#include "runtime/UncutFormTables.generated.h"
#include "runtime/UserSettingsStore.h"
#include "runtime/SettingsMenu.h"
#include "runtime/WorldDropTracker.h"
#include "runtime/SkillMotion.h"
#include "runtime/SlowMoment.h"

#include <spdlog/sinks/basic_file_sink.h>
#include <nlohmann/json.hpp>
#include <limits>

namespace
{
    namespace fs = std::filesystem;
    using namespace SkyrimPoE;

    constexpr auto kConfigPath = "Data/SKSE/Plugins/SkyrimPoE.ini";
    constexpr auto kManifestPath = "Data/SKSE/Plugins/SkyrimPoE/manifest.json";
    constexpr std::array<std::string_view, 5> kContentPaths{
        "SKSE/Plugins/SkyrimPoE/packs/core.json",
        "SKSE/Plugins/SkyrimPoE/packs/tree.json",
        "SKSE/Plugins/SkyrimPoE/packs/items.json",
        "SKSE/Plugins/SkyrimPoE/packs/rules.json",
        Runtime::FormIds::kPluginName
    };

    std::optional<Core::RulesPack> g_activeRules;
    Core::Config g_config;
    Core::DataPack g_dataPack;
    Core::PassiveTreeData g_treeData;
    Core::ItemData g_itemData;
    Core::Gen1ItemPack g_gen1Items;
    Core::CommandQueue g_commandQueue;
    Core::StatEngine g_statEngine;
    Core::EnergyShieldPool g_energyShield;
    Core::SkillSystem g_skillSystem;
    Core::CharmSystem g_charmSystem;
    Core::KillTracker g_killTracker;
    bool g_serializationInstalled = false;
    bool g_autoTestLoadStarted = false;

    void PreserveStartup(std::string reason)
    {
        SKSE::log::error("SkyrimPoE startup: {}", reason);
        Runtime::SaveLoad::SetContentCheck(std::nullopt, std::move(reason));
    }

    std::optional<std::uint32_t> ReadEspGeneration(std::vector<std::string>& reasons)
    {
        constexpr auto localId = Core::GemForms::kGenerationGlobal;
        constexpr std::string_view editorId = "SPOE_ContentGeneration";
        auto* data = RE::TESDataHandler::GetSingleton();
        const auto* plugin = data ? data->LookupModByName(Runtime::FormIds::kPluginName) : nullptr;
        if (!plugin || plugin->GetCompileIndex() == 0xFF) {
            reasons.emplace_back("SkyrimPoE.esp is not loaded.");
            return std::nullopt;
        }
        const auto* form = localId ? data->LookupForm(*localId, Runtime::FormIds::kPluginName) : nullptr;
        for (const auto* global : data->GetFormArray<RE::TESGlobal>()) {
            if (global && global != form && global->GetFile(0) == plugin &&
                editorId == global->GetFormEditorID()) {
                reasons.emplace_back("SkyrimPoE.esp: SPOE_ContentGeneration GLOB is not at the ledger FormID.");
                break;
            }
        }
        if (!form) {
            return std::nullopt;  // A missing marker is the generation-zero format.
        }
        const auto* marker = form->As<RE::TESGlobal>();
        if (!marker || form->GetFile(0) != plugin || form->IsDeleted() ||
            editorId != marker->GetFormEditorID() || marker->type.get() != RE::TESGlobal::Type::kShort ||
            !std::isfinite(marker->value) || marker->value < 0 ||
            marker->value > std::numeric_limits<std::int16_t>::max() || std::trunc(marker->value) != marker->value) {
            reasons.emplace_back("SkyrimPoE.esp: invalid SPOE_ContentGeneration GLOB at the ledger FormID.");
            return std::nullopt;
        }
        return static_cast<std::uint32_t>(marker->value);
    }

    std::optional<Core::SaveGeneration> LoadAndCheckContent() try
    {
        std::vector<std::string> reasons;
        g_activeRules.reset();
        std::array<nlohmann::json, kContentPaths.size() - 1> packMeta;
        std::array<Core::ContentFile, kContentPaths.size()> files;
        const auto load = [&](std::size_t index, auto& pack, Core::Gen1ItemPack* gen1 = nullptr) {
            const auto path = kContentPaths[index];
            files[index].path = path;
            try {
                auto bytes = Core::ReadContentFile(fs::path("Data") / path);
                try {
                    files[index].sha256 = Core::ContentSha256(bytes);
                } catch (const std::exception& e) {
                    reasons.push_back(std::format("{}: {}", path, e.what()));
                }
                std::string error;
                bool loaded = pack.LoadFromJsonString(bytes, &error);
                if (!loaded) {
                    reasons.push_back(std::format("{}: pack load failed: {}", path, error));
                } else if (gen1 && g_itemData.Generation() != 0) {
                    loaded = gen1->LoadFromJsonString(bytes, &error);
                    if (!loaded) {
                        reasons.push_back(std::format("{}: generation-one item pack load failed: {}", path, error));
                    }
                }
                const auto root = nlohmann::json::parse(bytes, nullptr, false);
                if (const auto meta = root.find("meta"); meta != root.end()) {
                    packMeta[index] = *meta;
                }
                return loaded;
            } catch (const std::exception& e) {
                reasons.push_back(std::format("{}: {}", path, e.what()));
                return false;
            }
        };
        if (load(0, g_dataPack)) {
            SKSE::log::info("DataPack loaded: generation={}, gems={}.", g_dataPack.Generation(), g_dataPack.AllGems().size());
        }
        if (load(1, g_treeData)) {
            SKSE::log::info("PassiveTreeData loaded: classes={}, nodes={}, masteryEffects={}.",
                g_treeData.Classes().size(), g_treeData.NodeCount(), g_treeData.MasteryEffectCount());
        }
        if (load(2, g_itemData, &g_gen1Items)) {
            SKSE::log::info("ItemData loaded: affixes={}, currencies={}, belts={}, charms={}, monsterMods={}, uniques={}.",
                g_itemData.AllAffixes().size(), g_itemData.AllCurrencies().size(), g_itemData.AllBelts().size(),
                g_itemData.AllCharms().size(), g_itemData.AllMonsterMods().size(), g_itemData.AllUniques().size());
            if (g_itemData.Generation() != 0) {
                SKSE::log::info("Gen1ItemPack loaded: affixes={}.", g_gen1Items.Affixes().size());
            }
        }
        Core::RulesPack rules;
        (void)load(3, rules);

        files.back().path = kContentPaths.back();
        try {
            auto bytes = Core::ReadContentFile(fs::path("Data") / files.back().path);
            files.back().sha256 = Core::ContentSha256(bytes);
        } catch (const std::exception& e) {
            reasons.push_back(std::format("{}: {}", files.back().path, e.what()));
        }
        nlohmann::json manifest;
        try {
            manifest = nlohmann::json::parse(Core::ReadContentFile(kManifestPath));
        } catch (const std::exception& e) {
            reasons.push_back(std::format("{}: {}", kManifestPath, e.what()));
        }
        const auto espGeneration = ReadEspGeneration(reasons);
        const auto check = Core::CheckContent(packMeta, manifest, files, espGeneration);
        reasons.insert(reasons.end(), check.reasons.begin(), check.reasons.end());
        if (!reasons.empty()) {
            for (const auto& reason : reasons) {
                SKSE::log::error("Content check failed: {}", reason);
            }
            PreserveStartup(std::format("콘텐츠 검사 실패. {} 자세한 이유는 SkyrimPoE.log를 확인하세요.", reasons.front()));
            return std::nullopt;
        }
        const auto& identity = *check.identity;
        g_activeRules.emplace(std::move(rules));
        Core::SetActiveContentGeneration(identity.contentGeneration);
        SKSE::log::info("Content check passed: {} {}, generation {}, build {}.",
            identity.game, identity.gameVersion, identity.contentGeneration, identity.buildId);
        return Core::SaveGeneration{
            identity.game, identity.contentGeneration, identity.gameVersion, identity.buildId, SKSE::GetPluginVersion().string(".")
        };
    } catch (const std::exception& e) {
        PreserveStartup(std::format("콘텐츠 검사 중 오류가 발생했습니다. {}", e.what()));
        return std::nullopt;
    } catch (...) {
        PreserveStartup("콘텐츠 검사 중 알 수 없는 오류가 발생했습니다. SkyrimPoE.log를 확인하세요.");
        return std::nullopt;
    }

    void SetupLogging()
    {
        auto logDir = SKSE::log::log_directory();
        if (!logDir) {
            return;
        }
        std::error_code ec;
        fs::create_directories(*logDir, ec);
        const auto logPath = *logDir / "SkyrimPoE.log";
        const auto prevPath = *logDir / "SkyrimPoE.previous.log";
        if (fs::exists(logPath, ec)) {
            fs::rename(logPath, prevPath, ec);
        }

        auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(logPath.string(), true);
        auto logger = std::make_shared<spdlog::logger>("global log", std::move(sink));
        logger->set_level(spdlog::level::info);
        logger->flush_on(spdlog::level::info);
        logger->set_pattern("[%Y-%m-%d %H:%M:%S.%e] [%l] %v");
        spdlog::set_default_logger(std::move(logger));
    }

    std::string VerifyEspForms(std::uint32_t contentGeneration, std::string_view version)
    {
        using namespace Runtime::FormIds;
        auto* data = RE::TESDataHandler::GetSingleton();
        std::vector<Core::EspFormObservation> observations;
        const auto check = [&](RE::FormType expectedType, std::string_view name, RE::FormID localId) {
            // The typed lookup returns null for both an absent form and a type mismatch.
            const auto* form = data ? data->LookupForm(localId, kPluginName) : nullptr;
            const auto* owner = form ? form->GetFile(0) : nullptr;
            observations.push_back({ name, localId, form != nullptr, form && form->GetFormType() == expectedType,
                owner && _stricmp(std::string(owner->GetFilename()).c_str(), std::string(kPluginName).c_str()) == 0,
                form && form->IsDeleted() });
        };

        check(RE::EffectSetting::FORMTYPE, "SPOE_ProxySpellEffect", kProxySpellEffect);
        check(RE::EffectSetting::FORMTYPE, "SPOE_ProxyPowerEffect", kProxyPowerEffect);

        for (const auto fid : kProxySpells) {
            check(RE::SpellItem::FORMTYPE, "SPOE_ProxySpell", fid);
        }
        for (const auto fid : kProxyPowers) {
            check(RE::SpellItem::FORMTYPE, "SPOE_ProxyPower", fid);
        }
        Core::GemForms::ObservePhysicalForms([&](const auto& entry) {
            const auto key = entry.legacyId.empty() ? entry.contentId : entry.legacyId;
            check(RE::TESObjectMISC::FORMTYPE, key, entry.localFormId);
        });
        if (contentGeneration == 1 && version == "1.0-dev") {
            for (const auto& gem : Core::GemForms::kDevelopmentForms)
                check(RE::TESObjectMISC::FORMTYPE, gem.contentId, gem.localFormId);
            check(RE::TESGlobal::FORMTYPE, "SPOE_RainMotion", kRainMotion);
            namespace Turrets = Runtime::TotemWorld;
            Turrets::BindForms(data);
            check(RE::SpellItem::FORMTYPE, Turrets::kPowerEditor, Turrets::kPower);
            if (!Turrets::Power()) observations.back().typeMatches = false;
            for (std::size_t body = 0; body < Turrets::kBodies.size(); ++body) {
                check(RE::TESNPC::FORMTYPE, Turrets::kBodies[body].editor, Turrets::kBodies[body].form);
                if (!Turrets::Base(static_cast<Turrets::Shape>(body))) observations.back().typeMatches = false;
            }
            for (std::size_t cue = 0; cue < Core::kSoundCueCount; ++cue)
                check(RE::BGSSoundDescriptorForm::FORMTYPE, Core::kSoundCueRules[cue].id, kSoundCueBase + static_cast<RE::FormID>(cue));
        }
        check(RE::BGSExplosion::FORMTYPE, "SPOE_Vfx_IceNova", kVfxIceNova);
        check(RE::BGSExplosion::FORMTYPE, "SPOE_Vfx_ShockNova", kVfxShockNova);

        // 4단계 폼(화폐 오브 12종 + 봉인 토큰 80종 + 빛기둥 마커 2종)
        for (const auto fid : kCurrencyOrbForms) {
            if (contentGeneration == 0 || !Core::IsGen1CurrencyLocalFormId(fid)) {
                check(RE::TESObjectMISC::FORMTYPE, "SPOE_Orb", fid);
            }
        }
        for (std::size_t off = 0; off < kSealedTokenCount; ++off) {
            const auto fid = kSealedTokenBase + static_cast<RE::FormID>(off);
            check(RE::TESObjectMISC::FORMTYPE, "SPOE_Tok", fid);
        }
        check(RE::TESObjectSTAT::FORMTYPE, "SPOE_LootBeam_Rare", kLootBeamRare);
        check(RE::TESObjectSTAT::FORMTYPE, "SPOE_LootBeam_Currency", kLootBeamCurrency);

        // 5단계 폼(벨트 5 + 벨트 토큰 10 + 주얼 3 + 참 6 + 투사체 3 + 폭발 VFX 1 + 고유 토큰 1 + 고유 빛기둥 1)
        for (const auto fid : kBeltBaseForms) {
            check(RE::TESObjectMISC::FORMTYPE, "SPOE_Belt", fid);
        }
        for (std::size_t off = 0; off < kBeltTokenCount; ++off) {
            const auto fid = kBeltTokenBase + static_cast<RE::FormID>(off);
            check(RE::TESObjectMISC::FORMTYPE, "SPOE_Tok_Belt", fid);
        }
        for (const auto fid : kJewelBaseForms) {
            check(RE::TESObjectMISC::FORMTYPE, "SPOE_Jewel", fid);
        }
        for (const auto fid : kCharmForms) {
            check(RE::TESObjectMISC::FORMTYPE, "SPOE_Charm", fid);
        }
        if (contentGeneration != 0) {
            for (const auto& form : Core::ItemForms::kCharmForms) {
                check(RE::TESObjectMISC::FORMTYPE, form.contentId, form.localFormId);
            }
            for (const auto& form : Core::ItemForms::kJewelForms) {
                check(RE::TESObjectMISC::FORMTYPE, form.contentId, form.localFormId);
            }
            for (const auto& form : Core::ItemForms::kBeltForms) {
                check(RE::TESObjectMISC::FORMTYPE, form.contentId, form.localFormId);
            }
        }
        check(RE::BGSProjectile::FORMTYPE, "SPOE_Proj_Fireball", kProjFireball);
        check(RE::BGSProjectile::FORMTYPE, "SPOE_Proj_FreezingPulse", kProjFreezingPulse);
        check(RE::BGSProjectile::FORMTYPE, "SPOE_Proj_Spark", kProjSpark);
        check(RE::BGSExplosion::FORMTYPE, "SPOE_Vfx_FireBurst", kVfxFireBurst);
        check(RE::TESObjectMISC::FORMTYPE, "SPOE_Tok_Unique", kUniqueSealedToken);
        check(RE::TESObjectSTAT::FORMTYPE, "SPOE_LootBeam_Unique", kLootBeamUnique);

        // 6단계 폼(지도 T1..T16 16종 + 4차 전직 공물 1종 + 지도 빛기둥 1종 = 18종, 누적 192폼 ESL)
        for (const auto fid : kMapItemForms) {
            check(RE::TESObjectMISC::FORMTYPE, "SPOE_Map", fid);
        }
        check(RE::TESObjectMISC::FORMTYPE, "SPOE_Tribute_Ascendancy4", kAscendancy4Tribute);
        check(RE::TESObjectSTAT::FORMTYPE, "SPOE_LootBeam_Map", kLootBeamMap);

        // 세대 1 추가 폼: 화폐, 미가공 젬, P4b-2 투사체
        if (contentGeneration >= 1) {
            check(RE::TESFaction::FORMTYPE, "SPOE_MapDeathRules", kMapDeathRulesFaction);
            for (const auto& entry : Core::CurrencyForms::kForms) {
                check(RE::TESObjectMISC::FORMTYPE, entry.contentId, entry.localFormId);
            }
            for (const auto& entry : Core::UncutForms::kForms) {
                check(RE::TESObjectMISC::FORMTYPE, entry.contentId, entry.localFormId);
            }
            for (const auto& entry : kGen1NewProjectileForms) {
                check(RE::BGSProjectile::FORMTYPE, entry.editorId, entry.localId);
                // 엔진은 대부분의 폼에서 EditorID를 버린다(EditorID를 남기는 모드가 있을 때만 읽힘). 읽힐 때만 대조한다.
                const auto* form = data ? data->LookupForm(entry.localId, kPluginName) : nullptr;
                const char* rawEditorId = form ? form->GetFormEditorID() : nullptr;
                const std::string_view editorId = rawEditorId ? rawEditorId : "";
                if (!editorId.empty() && editorId != entry.editorId) {
                    observations.back().typeMatches = false;
                    SKSE::log::error("{} form 0x{:06X}: EditorID '{}' (expected '{}').",
                        kPluginName, entry.localId, editorId, entry.editorId);
                }
            }
            check(RE::BGSExplosion::FORMTYPE, "SPOE_Vfx_ArcBolt", kVfxArcBolt);
            check(RE::BGSExplosion::FORMTYPE, "SPOE_Vfx_SlamBurst", kVfxSlamBurst);
        }

        auto result = Core::CheckEspForms(observations);
        SKSE::log::info("{} form verification: {} found, {} missing. {} failed (type={}, owner={}, deleted={}).",
            kPluginName, result.found, result.missing, result.failedForms, result.wrongType, result.wrongOwner, result.deleted);
        return std::move(result.reason);
    }

    // 개발용 1.0 트리는 별도 마커와 보조 파일 3개가 모두 있을 때만 읽는다.
    // 정식 팩·ESP 검사가 먼저 성공해야 하며 CPU와 UI는 동일한 JSON 바이트를 사용한다.
    void LoadChoiceTrial(Core::SaveGeneration& identity)
    {
        if (identity.game != "poe2" || identity.contentGeneration != 1 || identity.gameVersion != "0.5")
            throw std::runtime_error("Choice trial requires the verified 0.5 base");
        const fs::path panel = "Data/Magelight/SkyrimPoE/views/panel";
        const auto script = Core::ReadContentFile(panel / "tree-choices.js");
        const auto page = Core::ReadContentFile(panel / "index-choices.html");
        const auto runner = Core::ReadContentFile(panel / "test-choice-ingame.js");
        constexpr std::string_view prefix = "window.POE_TREE = ";
        constexpr std::string_view separator = ";\nwindow.POE_TREE.meta.buildId = \"";
        const auto end = script.rfind(separator);
        if (!script.starts_with(prefix) || end == std::string::npos || end <= prefix.size() ||
            page.empty() || runner.empty()) throw std::runtime_error("Incomplete choice trial");
        const auto raw = script.substr(prefix.size(), end - prefix.size());
        const auto id = Core::ContentSha256(identity.buildId + "\n" + raw + "\n" + page + "\n" + runner).substr(0, 16);
        if (script.substr(end + separator.size()) != id + "\";\n")
            throw std::runtime_error("Choice trial belongs to a different build");
        const auto meta = nlohmann::json::parse(raw).at("meta");
        if (meta.at("schema") != "skyrimpoe.treePreview" || meta.at("schemaVersion") != 2 ||
            meta.at("game") != "poe2" || meta.at("gameVersion") != "1.0-preview" ||
            meta.at("gameDataVersion").get<std::string>() != Core::kClientDataVersion || meta.at("pobVersion") != "0.25.0" ||
            meta.at("contentGeneration") != 1 || meta.contains("buildId"))
            throw std::runtime_error("Unexpected choice trial data");
        Core::PassiveTreeData candidate;
        std::string error;
        if (!candidate.LoadFromJsonString(raw, &error) || !candidate.UsesChoiceRules() ||
            candidate.NodeCount() != 5002 || candidate.SkillCatalog().skills.size() != 27)
            throw std::runtime_error("Choice trial tree failed validation: " + error);
        g_treeData = std::move(candidate);
        SKSE::log::info("Choice trial only: 1.0-preview tree {} on 0.5 base {}.", id, identity.buildId);
        identity.gameVersion = "1.0-preview";
        identity.buildId = id;
    }

    void OnDataLoaded() try
    {
        // 규칙 팩을 검증한 뒤 팩 기본값에 INI 설정을 적용한다.
        auto generation = LoadAndCheckContent();
        const auto cfgRes = Core::LoadConfigFromFile(kConfigPath);
        g_config = cfgRes.config;
        SKSE::log::info("Config loaded from '{}' (fileFound={}, budgetMs={:.2f}, giveStarterGems={}).",
            kConfigPath, cfgRes.fileFound, g_config.mainUpdateBudgetMs, g_config.giveStarterGems);
        for (const auto& w : cfgRes.warnings) {
            SKSE::log::warn("Config warning: {}", w);
        }
        Runtime::UserSettingsStore::Load(g_config);

        if (generation && g_serializationInstalled) {
            if (auto reason = VerifyEspForms(generation->contentGeneration, generation->gameVersion); !reason.empty()) {
                PreserveStartup(std::move(reason));
                generation.reset();
            } else {
                Runtime::MapPackRuntime::Initialize();
            }
        }

        // 4. 주 갱신 훅을 먼저 설치해 CommandQueue 드레인을 보장한 뒤 전투·스킬·처치·아이템 훅을 건다.
        const bool hookInstalled = Runtime::MainUpdateHook::Install(&g_commandQueue, &g_statEngine, &g_dataPack, &g_config);
        if (!hookInstalled) {
            SKSE::log::error("MainUpdateHook installation failed. Combat/skill hooks skipped.");
        }

        if (!generation) {
            return;
        }
        if (!g_serializationInstalled || !hookInstalled) {
            PreserveStartup(!g_serializationInstalled ?
                "SKSE 직렬화 콜백을 등록하지 못했습니다." : "주 갱신 훅을 설치하지 못했습니다.");
            return;
        }

        Runtime::SkillExecution::Initialize(&g_killTracker, &g_statEngine);
        Runtime::HitReaction::Initialize(&g_commandQueue, &g_config);
        Runtime::CameraShake::Initialize(&g_config);
        const auto* gen1Items = generation->contentGeneration == 1 ? &g_gen1Items : nullptr;
        auto* legacyCharms = gen1Items ? nullptr : &g_charmSystem;
        Runtime::GridProvider::Initialize(gen1Items, &g_dataPack, &g_statEngine,
            g_config.gridEnabled, g_config.gridDrops);
        Runtime::Gen1CharmRuntime::Initialize(gen1Items);
        Runtime::EquipmentSync::Initialize(&g_itemData, legacyCharms, gen1Items);
        Runtime::CraftingRuntime::Initialize(&g_itemData, &g_dataPack, &g_treeData, &g_config,
            legacyCharms, &g_statEngine, gen1Items);
        Runtime::WorldDropTracker::Initialize(&g_itemData, &g_config, gen1Items);
        Runtime::MapDeviceRuntime::Initialize(
            &g_commandQueue, &g_statEngine, &g_itemData, &g_treeData, &g_config, &g_energyShield, legacyCharms, cfgRes.mapTravel);
        Runtime::MapDeviceRuntime::InstallReturnDoorSink();
        Runtime::MonsterRuntime::Initialize(&g_statEngine, &g_itemData, &g_dataPack, &g_config);
        Runtime::AilmentRuntime::Initialize(&g_statEngine, legacyCharms, &g_dataPack, &g_config);
        Runtime::NativeAttackRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config);
        (void)Runtime::GemInventory::Install(&g_commandQueue);
        (void)Runtime::ItemTracker::Install(&g_commandQueue, []() {
            Runtime::EquipmentSync::MarkDirty();
        });
        (void)Runtime::DeathListener::Install(&g_killTracker, &g_commandQueue, &g_config, &g_statEngine, legacyCharms);
        (void)Runtime::CombatHooks::Install(
            &g_commandQueue, &g_statEngine, &g_energyShield, &g_killTracker, &g_dataPack, &g_config, &g_skillSystem, legacyCharms);
        (void)Runtime::CycloneRuntime::Install(
            &g_commandQueue, &g_statEngine, &g_skillSystem, &g_dataPack, &g_config);
        (void)Runtime::ProjectileRuntime::Install(
            &g_commandQueue, &g_statEngine, &g_skillSystem, &g_dataPack, &g_config);
        if (generation->contentGeneration == 1) {
            Runtime::BowCombatRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config);
            Runtime::BowShotRuntime::Install();
            Runtime::CameraHold::Enable();
        }
        Runtime::SkillCombo::Install(&g_commandQueue, &g_dataPack);
        (void)Runtime::ProxySpellRuntime::Install(
            &g_commandQueue, &g_statEngine, &g_skillSystem, &g_dataPack, &g_config);
        Runtime::NativeSpellRuntime::Initialize(
            &g_commandQueue, &g_statEngine, &g_dataPack, &g_config);
        Runtime::MetaRuntime::Initialize(&g_commandQueue, &g_statEngine, &g_dataPack, &g_config);
        Runtime::BuffRuntime::Initialize(&g_statEngine, &g_dataPack, &g_config);
        Runtime::SandDiskRuntime::Initialize(&g_statEngine, &g_dataPack, &g_config);
        Runtime::BladePillarRuntime::Initialize(&g_statEngine, &g_dataPack, &g_config);
        Runtime::SkillBuffRuntime::Initialize(&g_statEngine, &g_dataPack);
        Runtime::ElementalFieldRuntime::Initialize(&g_statEngine, &g_dataPack, &g_config);
        Runtime::WarcryRuntime::Initialize(&g_statEngine, &g_dataPack, &g_config);
        Runtime::SwordSkillRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config);
        Runtime::CrushRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config, &g_skillSystem);
        Runtime::DaggerSkillRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config, &g_skillSystem);
        Runtime::SpiritRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config, &g_skillSystem);
        Runtime::RallyRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config, &g_skillSystem);
        Runtime::RetinueRuntime::Initialize(&g_dataPack, &g_statEngine, &g_config, &g_skillSystem);
        Runtime::MeleeReachRuntime::Install(&g_statEngine);
        Runtime::SummonLimitRuntime::Install(&g_statEngine);
        Runtime::BodyBend::Install();
        Runtime::CastShow::Install();
        Runtime::BloodLossRuntime::Initialize(&g_statEngine, &g_dataPack);
        Runtime::RunicWardRuntime::Initialize(&g_statEngine);
        Runtime::InfusionRuntime::Initialize(&g_statEngine);
        Runtime::BreachRuntime::Initialize(&g_statEngine);
        Runtime::AutoTest::Install(*generation,
            &g_commandQueue, &g_statEngine, &g_energyShield, &g_killTracker, &g_dataPack, &g_treeData, &g_itemData, &g_config,
            &g_skillSystem, legacyCharms);
        if (Runtime::AutoTest::IsChoiceTrial()) LoadChoiceTrial(*generation);
        if (generation->contentGeneration == 1 && g_treeData.UsesChoiceRules())
            Runtime::ProjectileRuntime::InstallNativePierceTracking();
        (void)Runtime::UiBridge::Install(
            &g_commandQueue, &g_statEngine, &g_energyShield, &g_dataPack, &g_treeData, &g_itemData, &g_config,
            &g_skillSystem, legacyCharms, gen1Items);
        Runtime::TrueHudBridge::Initialize(&g_config);  // 결정 184 ④·186: 선택 연동(기본 끔)
        Runtime::SettingsMenu::Install();  // 결정 556: 선택 연동(SKSE Menu Framework가 있으면)

        Runtime::SaveLoad::AddRevertCallback([]() {
            Runtime::MonsterRuntime::ResetOnRevert();
            Runtime::AilmentRuntime::ResetOnRevert();
            Runtime::ProjectileRuntime::ResetOnRevert();
            Runtime::BowShotRuntime::Reset();
            Runtime::ProxySpellRuntime::ResetOnRevert();
            Runtime::SkillCombo::Reset();
            Runtime::NativeSpellRuntime::ResetOnRevert();
            Runtime::MetaRuntime::ResetOnRevert();
            Runtime::BuffRuntime::ResetOnRevert();
            Runtime::SandDiskRuntime::Reset();
            Runtime::BladePillarRuntime::Reset();
            Runtime::SkillBuffRuntime::Reset();
            Runtime::ElementalFieldRuntime::Reset();
            Runtime::WarcryRuntime::Reset();
            Runtime::SwordSkillRuntime::Reset();
            Runtime::CrushRuntime::Reset();
            Runtime::DaggerSkillRuntime::Reset();
            Runtime::SpiritRuntime::Reset();
            Runtime::RallyRuntime::Reset();
            Runtime::RetinueRuntime::Reset();
            Runtime::MeleeReachRuntime::Reset();
            Runtime::BloodLossRuntime::Reset();
            Runtime::RunicWardRuntime::Reset();
            Runtime::InfusionRuntime::Reset();
            Runtime::BreachRuntime::Reset();
            Runtime::SkillMotion::Reset();
            Runtime::CameraHold::Reset();
            Runtime::SlowMoment::Reset();
            Runtime::HitImpact::Reset();
            Runtime::BodyLook::Reset();
            Runtime::BlastLight::ResetSoon();
            Runtime::CompanionActors::Reset();
            Runtime::SkillCues::Reset();
            Runtime::SoundEffects::Reset();
        });

        // 주 갱신 스레드 프레임 콜백 등록: 지도 장치 + 장비 동기화 + 바닥 드랍/빛기둥 + 몬스터/상태이상/투사체/대리주문 + 풀/ES/참 + 사이클론·CoC + HUD/UI + 자동 시험
        Runtime::MainUpdateHook::AddFrameCallback([](RE::Main* main, double realDt) {
            auto* ui = RE::UI::GetSingleton();
            const bool paused = ui && ui->GameIsPaused();
            // 우리가 시간을 늦춘 동안에는 스킬과 상태도 게임과 같이 느리게 흐른다. 카메라는 실제 시간으로 움직인다.
            const double dt = Runtime::SlowMoment::Update(realDt, paused);
            // 재검수 R-9: 맡겨 둔 SpeedMult 원복은 안전 제거 뒤에도 계속 다시 시도한다(우리가 건 수정치만 되돌리므로 재오염이 아님).
            Runtime::SaveLoad::RetryPendingSpeedReverts(dt, paused);
            Runtime::MapDeviceRuntime::Tick(dt, paused);
            if (!Runtime::MapDeviceRuntime::IsUninstallCleanupArmed()) {
                Runtime::EquipmentSync::FlushIfDirty();
                Runtime::WorldDropTracker::Tick(dt, paused);
                if (!paused) {
                    Runtime::RunicWardRuntime::Update(dt);
                    Runtime::InfusionRuntime::Update(dt);
                    Runtime::BreachRuntime::Update(dt);
                }
                Runtime::MonsterRuntime::Tick(dt, paused);
                Runtime::AilmentRuntime::Tick(dt, paused);
                Runtime::ProjectileRuntime::Tick(dt, paused);
                Runtime::SkillCombo::Update(paused ? 0.0 : dt);
                Runtime::ProxySpellRuntime::Tick(dt, paused);
                Runtime::NativeSpellRuntime::Tick(dt, paused);
                Runtime::MetaRuntime::Tick(dt, paused);
                Runtime::BuffRuntime::Tick(dt, paused);
                if (!paused) Runtime::SandDiskRuntime::Update(dt);
                if (!paused) Runtime::BladePillarRuntime::Update(dt);
                if (!paused) {
                    Runtime::SkillBuffRuntime::Tick(dt);
                    Runtime::ElementalFieldRuntime::Tick(dt);
                    Runtime::WarcryRuntime::Tick(dt);
                    Runtime::SwordSkillRuntime::Tick(dt);
                    Runtime::CrushRuntime::Tick(dt);
                    Runtime::DaggerSkillRuntime::Tick(dt);
                    Runtime::SpiritRuntime::Tick(dt);
                    Runtime::RallyRuntime::Tick(dt);
                    Runtime::RetinueRuntime::Tick(dt);
                }
                if (!paused) Runtime::MeleeReachRuntime::Tick();
                if (!paused) Runtime::BloodLossRuntime::Update();
                Runtime::CombatHooks::TickPlayerPools(dt, paused);
                Runtime::CycloneRuntime::Tick(dt, paused);
            } else {
                if (!paused) Runtime::TotemWorld::Tick(dt);
                Runtime::SandDiskRuntime::Reset();
                Runtime::BladePillarRuntime::Reset();
                Runtime::SkillBuffRuntime::Reset();
                Runtime::ElementalFieldRuntime::Reset();
                Runtime::WarcryRuntime::Reset();
                Runtime::SwordSkillRuntime::Reset();
                Runtime::CrushRuntime::Reset();
                Runtime::DaggerSkillRuntime::Reset();
                Runtime::SpiritRuntime::Reset();
                Runtime::RallyRuntime::Reset();
                Runtime::RetinueRuntime::Reset();
                Runtime::MeleeReachRuntime::Reset();
                Runtime::BloodLossRuntime::Reset();
                Runtime::RunicWardRuntime::Reset();
                Runtime::InfusionRuntime::Reset();
                Runtime::BreachRuntime::Reset();
                Runtime::SkillMotion::Reset();
                Runtime::HitImpact::Reset();
                Runtime::BodyLook::Reset();
                Runtime::BlastLight::Reset();
                Runtime::SkillCues::Reset();
            }
            if (!paused) Runtime::SkillMotion::Update(dt);
            Runtime::CameraHold::Update(realDt, paused);
            if (!paused) Runtime::HitImpact::Update(dt);
            // 메타·버프 소비 뒤 비용을 결제한다. 안전 제거가 시작된 프레임에도 남은 화살을 비운다.
            Runtime::BowCombatRuntime::Tick(dt, paused);
            // Previously reserved damage and bow costs have priority over a new placement.
            if (!Runtime::MapDeviceRuntime::IsUninstallCleanupArmed())
                Runtime::TotemRuntime::Tick(RE::PlayerCharacter::GetSingleton(), g_statEngine, dt, paused);
            Runtime::CompanionActors::Update(dt, paused);
            Runtime::SkillCues::Update(dt, paused);
            Runtime::SoundEffects::Update(dt, paused);
            Runtime::ModelEffects::Update();
            if (!paused) Runtime::BlastLight::Update(dt);
            Runtime::BodyLook::Update();
            Runtime::GridProvider::Tick();
            Runtime::UiBridge::Tick(main);
            Runtime::AutoTest::Tick(main, realDt);
        });

        Runtime::SaveLoad::SetContentCheck(std::move(generation), "콘텐츠 검사와 런타임 초기화를 마쳤습니다.");
        Runtime::SaveLoad::SyncStateToStatEngine();
        SKSE::log::info("SkyrimPoE Stage 6 runtime initialization complete.");
    } catch (const std::exception& e) {
        PreserveStartup(std::format("런타임 초기화 중 오류가 발생했습니다. {}", e.what()));
    } catch (...) {
        PreserveStartup("런타임 초기화 중 알 수 없는 오류가 발생했습니다. SkyrimPoE.log를 확인하세요.");
    }

    void OnSkseMessage(SKSE::MessagingInterface::Message* msg)
    {
        if (!msg) {
            return;
        }
        try {
            switch (msg->type) {
            case SKSE::MessagingInterface::kDataLoaded:
                OnDataLoaded();
                break;
            case SKSE::MessagingInterface::kPreLoadGame: {
                Runtime::CameraHold::Release();
                Runtime::BowCombatRuntime::ClearRainMotion();
                Runtime::GridProvider::ResetWorld();
                Runtime::SkyUiTooltip::ResetWorld();
                Runtime::BowShotRuntime::Reset();
                const bool notifyAutoTest = Runtime::ModState::AllowsGameplay() || Runtime::AutoTest::UsesTestSession();
                Runtime::SaveLoad::OnGameLoadStarted();
                Runtime::MapDeviceRuntime::DisarmUninstallCleanup();
                Runtime::UiBridge::ClosePanelOnMainThread();
                (void)g_commandQueue.BumpGenerationAndClear();
                g_autoTestLoadStarted = notifyAutoTest;
                if (g_autoTestLoadStarted) {
                    Runtime::AutoTest::OnPreLoadGame(*msg);
                }
                break;
            }
            case SKSE::MessagingInterface::kNewGame:
                Runtime::BowCombatRuntime::ClearRainMotion();
                Runtime::GridProvider::ResetWorld();
                Runtime::SkyUiTooltip::ResetWorld();
                Runtime::SaveLoad::SchedulePostLoadOrNewGameInit(true);
                if (Runtime::ModState::AllowsGameplay() || Runtime::AutoTest::UsesTestSession()) {
                    Runtime::AutoTest::OnNewGame();
                }
                break;
            case SKSE::MessagingInterface::kPostLoadGame: {
                Runtime::BowCombatRuntime::ClearRainMotion();
                const bool notifyAutoTest = std::exchange(g_autoTestLoadStarted, false) || Runtime::AutoTest::UsesTestSession();
                Runtime::SaveLoad::OnGameLoadFinished(msg->data != nullptr);
                if (notifyAutoTest) {
                    Runtime::AutoTest::OnPostLoadGame(msg->data != nullptr);
                }
                break;
            }
            case SKSE::MessagingInterface::kSaveGame:
                if (Runtime::ModState::AllowsGameplay() || Runtime::AutoTest::UsesTestSession()) {
                    Runtime::AutoTest::OnSaveGame(*msg);
                }
                break;
            default:
                break;
            }
        } catch (const std::exception& e) {
            SKSE::log::error("SKSE message {} handling exception: {}", msg->type, e.what());
        } catch (...) {
            SKSE::log::error("SKSE message {} handling unknown exception.", msg->type);
        }
    }
}

const SkyrimPoE::Core::RulesPack* SkyrimPoE::Core::GetRulesPack() noexcept
{
    return g_activeRules ? &*g_activeRules : nullptr;
}

SkyrimPoE::Core::EnergyShieldPool& SkyrimPoE::Core::GetPlayerEnergyShield() noexcept
{
    return g_energyShield;
}

SKSEPluginLoad(const SKSE::LoadInterface* skse)
{
    try {
        SetupLogging();
        // M5~M9 후속 훅을 포함해 여유 있는 1024바이트 트램펄린을 SKSE::Init에서 통합 확보한다.
        SKSE::Init(skse, { .log = false, .trampoline = true, .trampolineSize = 1024 });

        const auto runtimeVer = skse->RuntimeVersion();
        SKSE::log::info("SkyrimPoE {} starting on Skyrim runtime {}.",
            SKSE::GetPluginVersion().string("."),
            runtimeVer.string("."));

        if (!Runtime::Addresses::IsVerifiedRuntime(runtimeVer)) {
            SKSE::log::warn("Unverified Skyrim runtime {} (Stage 2 first slice supports AE 1.6.1170 only; decision 141). No hooks installed.",
                runtimeVer.string("."));
            return true;
        }

        const auto addressLibrary = fs::path("Data/SKSE/Plugins") /
            std::format("versionlib-{}.bin", runtimeVer.string());
        if (!fs::is_regular_file(addressLibrary)) {
            SKSE::log::error("Address Library file '{}' not found. No hooks installed.", addressLibrary.string());
            return true;
        }

        const auto* messaging = SKSE::GetMessagingInterface();
        if (!messaging || !messaging->RegisterListener(OnSkseMessage)) {
            SKSE::log::error("SKSE MessagingInterface registration failed.");
            return true;
        }

        Runtime::GridProvider::Listen(messaging);

        // SKSE 직렬화 콜백은 SKSEPluginLoad 단계에서 등록한다.
        g_serializationInstalled = Runtime::SaveLoad::Install(
            &g_commandQueue, &g_statEngine, &g_dataPack, &g_treeData, &g_config, &g_itemData, &g_charmSystem,
            &g_gen1Items);
    } catch (const std::exception& e) {
        SKSE::log::error("SkyrimPoE startup exception: {}", e.what());
    } catch (...) {
        REX::W32::OutputDebugStringA("SkyrimPoE: unknown startup exception.\n");
    }
    return true;
}
