#include "core/Config.h"
#include "core/RulesPack.h"
#include "core/UserSettings.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        std::string_view Trim(std::string_view sv)
        {
            constexpr std::string_view ws = " \t\r\n";
            const auto first = sv.find_first_not_of(ws);
            if (first == std::string_view::npos) {
                return {};
            }
            const auto last = sv.find_last_not_of(ws);
            return sv.substr(first, last - first + 1);
        }

        bool ParseBool(std::string_view v, bool& out)
        {
            if (v == "true" || v == "1" || v == "TRUE" || v == "True") {
                out = true;
                return true;
            }
            if (v == "false" || v == "0" || v == "FALSE" || v == "False") {
                out = false;
                return true;
            }
            return false;
        }

        bool ParseUint(std::string_view v, std::uint32_t& out)
        {
            int base = 10;
            if (v.starts_with("0x") || v.starts_with("0X")) {
                v.remove_prefix(2);
                base = 16;
            }
            if (v.empty()) {
                return false;
            }
            std::uint32_t parsed = 0;
            const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), parsed, base);
            if (ec != std::errc{} || ptr != v.data() + v.size()) {
                return false;
            }
            out = parsed;
            return true;
        }

        // DirectInput 스캔 코드. 0은 없음이고, Esc(1)는 패널을 닫는 키라 쓸 수 없다.
        bool ParsePanelKey(std::string_view v, std::uint32_t& out)
        {
            return ParseUint(v, out) && out <= 0xFF && out != 0x01;
        }

        bool ParseInt(std::string_view v, std::int32_t& out)
        {
            if (v.empty()) {
                return false;
            }
            std::int32_t parsed = 0;
            const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), parsed, 10);
            if (ec != std::errc{} || ptr != v.data() + v.size()) {
                return false;
            }
            out = parsed;
            return true;
        }

        bool ParseDouble(std::string_view v, double& out)
        {
            if (v.empty()) {
                return false;
            }
            double parsed = 0.0;
            const auto [ptr, ec] = std::from_chars(v.data(), v.data() + v.size(), parsed);
            if (ec != std::errc{} || ptr != v.data() + v.size() || !std::isfinite(parsed)) {
                return false;
            }
            out = parsed;
            return true;
        }

        bool ParseSpiritMilestoneRewards(std::string_view value, std::array<std::uint32_t, 4>& rewards)
        {
            for (std::size_t i = 0; i < rewards.size(); ++i) {
                const auto comma = value.find(',');
                const bool last = i + 1 == rewards.size();
                if (last != (comma == std::string_view::npos) ||
                    !ParseUint(Trim(value.substr(0, comma)), rewards[i]) || rewards[i] > 500) {
                    return false;
                }
                if (!last) {
                    value.remove_prefix(comma + 1);
                }
            }
            return true;
        }
    }

    std::uint32_t Config::DefaultSpiritBase() noexcept
    {
        const auto* pack = GetRulesPack();
        const auto* rules = pack ? pack->Values() : nullptr;
        return rules ? rules->projectSpirit.base : 0u;
    }

    const std::array<std::uint32_t, 4>& SpiritMilestoneRewards(const RuleValues& rules, const Config* config) noexcept
    {
        return config && config->spiritMilestoneRewards ? *config->spiritMilestoneRewards : rules.projectSpirit.achievementRewards;
    }

    std::uint32_t ComputeSpirit(std::uint32_t achievementMask, const RuleValues& rules, const Config* config) noexcept
    {
        const auto& rewards = SpiritMilestoneRewards(rules, config);
        std::uint64_t total = config ? config->spiritBase : rules.projectSpirit.base;
        for (std::size_t bit = 0; bit < rewards.size(); ++bit) {
            if ((achievementMask & (1u << bit)) != 0) {
                total += rewards[bit];
            }
        }
        return static_cast<std::uint32_t>(std::min<std::uint64_t>(total, std::numeric_limits<std::uint32_t>::max()));
    }

    ConfigLoadResult LoadConfigFromString(std::string_view content)
    {
        ConfigLoadResult result;
        std::string section;
        bool firstLine = true;
        bool warnedLegacySpirit = false;
        std::size_t pos = 0;
        while (pos <= content.size()) {
            const auto nl = content.find('\n', pos);
            const auto rawLine = (nl == std::string_view::npos) ? content.substr(pos) : content.substr(pos, nl - pos);
            pos = (nl == std::string_view::npos) ? (content.size() + 1) : (nl + 1);

            auto line = rawLine;
            if (firstLine) {
                firstLine = false;
                if (line.starts_with("\xEF\xBB\xBF")) {
                    line.remove_prefix(3);
                }
            }
            if (const auto comment = line.find_first_of(";#"); comment != std::string_view::npos) {
                line = line.substr(0, comment);
            }
            line = Trim(line);
            if (line.empty()) {
                continue;
            }
            if (line.front() == '[' && line.back() == ']') {
                section = std::string(Trim(line.substr(1, line.size() - 2)));
                continue;
            }
            const auto eq = line.find('=');
            if (eq == std::string_view::npos) {
                result.warnings.emplace_back("Malformed INI line ignored: " + std::string(line));
                continue;
            }
            const auto key = Trim(line.substr(0, eq));
            const auto val = Trim(line.substr(eq + 1));

            auto& c = result.config;
            auto warnInvalid = [&]() {
                result.warnings.emplace_back("Invalid INI value for [" + section + "] " + std::string(key) + " = " + std::string(val));
            };

            if (section == "Grid") {
                if (key == "Enable") {
                    if (!ParseBool(val, c.gridEnabled)) warnInvalid();
                } else if (key == "EnableDrops") {
                    if (!ParseBool(val, c.gridDrops)) warnInvalid();
                } else warnInvalid();
            } else if (section == "General") {
                if (key == "PanelKey") {
                    std::uint32_t u = 0;
                    if (ParsePanelKey(val, u)) c.panelKey = u; else warnInvalid();
                } else if (key == "YieldToFrenzy") {
                    if (!ParseBool(val, c.yieldToFrenzy)) warnInvalid();
                } else if (key == "GiveStarterGems") {
                    if (!ParseBool(val, c.giveStarterGems)) warnInvalid();
                } else if (key == "TrueHudSpecialBar") {
                    if (!ParseBool(val, c.trueHudSpecialBar)) warnInvalid();
                } else if (key == "StarterSockets") {
                    std::uint32_t u = 0;
                    if (ParseUint(val, u) && u >= 1 && u <= kMaxGemSockets) c.starterSockets = static_cast<std::uint8_t>(u); else warnInvalid();
                } else if (key == "MainUpdateBudgetMs") {
                    double d = 0.0;
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 50.0) c.mainUpdateBudgetMs = d; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Conversion") {
                double d = 0.0;
                std::uint32_t u = 0;
                if (key == "OffenseK") {
                    if (ParseDouble(val, d) && d > 0.0) c.offenseK = d; else warnInvalid();
                } else if (key == "OffenseBaseHits") {
                    if (ParseDouble(val, d) && d > 0.0) c.offenseBaseHits = d; else warnInvalid();
                } else if (key == "BaseHitRate") {
                    if (ParseDouble(val, d) && d > 0.0) c.baseHitRate = d; else warnInvalid();
                } else if (key == "OffenseRollback") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.offenseRollback = d; else warnInvalid();
                } else if (key == "DefenseRollback") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.defenseRollback = d; else warnInvalid();
                } else if (key == "DefenseDref") {
                    if (ParseDouble(val, d) && d > 0.0) c.defenseDref = d; else warnInvalid();
                } else if (key == "ExpectedArmorIncrease") {
                    if (ParseDouble(val, d) && d >= 0.0) c.expectedArmorIncrease = d; else warnInvalid();
                } else if (key == "ExpectedLifeIncrease") {
                    if (ParseDouble(val, d) && d >= 0.0) c.expectedLifeIncrease = d; else warnInvalid();
                } else if (key == "ExpectedManaIncrease") {
                    if (ParseDouble(val, d) && d >= 0.0) c.expectedManaIncrease = d; else warnInvalid();
                } else if (key == "ExpectedResistAffixes") {
                    if (ParseDouble(val, d) && d >= 0.0) c.expectedResistAffixes = d; else warnInvalid();
                } else if (key == "Act5Level") {
                    if (ParseUint(val, u) && u >= 1 && u <= kMaxExileLevel) c.act5Level = u; else warnInvalid();
                } else if (key == "Act10Level") {
                    if (ParseUint(val, u) && u >= 1 && u <= kMaxExileLevel) c.act10Level = u; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Experience") {
                double d = 0.0;
                std::int32_t i = 0;
                if (key == "LevelDiffClamp") {
                    if (ParseInt(val, i) && i >= 0 && i <= 50) c.levelDiffClamp = i; else warnInvalid();
                } else if (key == "BossLevelBonus") {
                    if (ParseInt(val, i) && i >= 0 && i <= 20) c.bossLevelBonus = i; else warnInvalid();
                } else if (key == "MaxBossLevelBonus") {
                    if (ParseInt(val, i) && i >= 0 && i <= 20) c.maxBossLevelBonus = i; else warnInvalid();
                } else if (key == "HigherEnemyBonusPerLevel") {
                    if (ParseDouble(val, d) && d >= 0.0) c.higherEnemyBonusPerLevel = d; else warnInvalid();
                } else if (key == "HigherEnemyMaxMultiplier") {
                    if (ParseDouble(val, d) && d >= 1.0) c.higherEnemyMaxMultiplier = d; else warnInvalid();
                } else if (key == "LowerEnemyMinMultiplier") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.lowerEnemyMinMultiplier = d; else warnInvalid();
                } else if (key == "KillsBase") {
                    if (ParseDouble(val, d) && d > 0.0) c.killsBase = d; else warnInvalid();
                } else if (key == "KillsSlope") {
                    if (ParseDouble(val, d) && d >= 0.0) c.killsSlope = d; else warnInvalid();
                } else if (key == "BaseKillXp") {
                    if (ParseDouble(val, d) && d > 0.0) c.baseKillXp = d; else warnInvalid();
                } else if (key == "GemXpRatio") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.gemXpRatio = d; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Cyclone") {
                double d = 0.0;
                if (key == "PowerAttackInput") {
                    if (val == "rightHand" || val == "leftHand" || val == "both") {
                        c.powerAttackInput = std::string(val);
                    } else {
                        warnInvalid();
                    }
                } else if (key == "MinChannelSeconds") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 5.0) c.minChannelSeconds = d; else warnInvalid();
                } else if (key == "ChannelIgnoreStagger") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 10.0) c.channelIgnoreStagger = d; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "PassiveTree") {
                std::uint32_t u = 0;
                std::int32_t i = 0;
                if (key == "TreePanelKey") {
                    if (ParsePanelKey(val, u)) c.treePanelKey = u; else warnInvalid();
                } else if (key == "FreePassiveRefund") {
                    if (!ParseBool(val, c.freePassiveRefund)) warnInvalid();
                } else if (key == "SimpleImeMode") {
                    // 결정 311: 한글 입력은 Magelight UI가 맡아 자체 SimpleIME 다리를 없앴다. 예전 INI의 키는 경고만 남긴다.
                    result.warnings.emplace_back("Ignored [PassiveTree] SimpleImeMode; Magelight UI handles text input now.");
                } else if (key == "BonusPassivePoints") {
                    if (ParseInt(val, i) && i >= 0 && i <= 200) c.bonusPassivePoints = i; else warnInvalid();
                } else if (key == "BonusAscendancyPoints") {
                    if (ParseInt(val, i) && i >= 0 && i <= static_cast<std::int32_t>(kMaxAscendancyPoints)) {
                        c.bonusAscendancyPoints = i;
                    } else {
                        warnInvalid();
                    }
                } else {
                    warnInvalid();
                }
            } else if (section == "Items") {
                std::uint32_t u = 0;
                if (key == "GearPanelKey") {
                    if (ParsePanelKey(val, u)) c.gearPanelKey = u; else warnInvalid();
                } else if (key == "GiveStarterCurrency") {
                    if (!ParseBool(val, c.giveStarterCurrency)) warnInvalid();
                } else if (key == "EnforceGemRequirements") {
                    if (!ParseBool(val, c.enforceGemRequirements)) warnInvalid();
                } else if (key == "IncludeModdedBasesInTokenPool") {
                    if (!ParseBool(val, c.includeModdedBasesInTokenPool)) warnInvalid();
                } else if (key == "AscendancyRefundCost") {
                    if (ParseUint(val, u) && u >= 1 && u <= 50) c.ascendancyRefundCost = u; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Loot") {
                double d = 0.0;
                std::uint32_t u = 0;
                if (key == "EnableLootDrops") {
                    if (!ParseBool(val, c.enableLootDrops)) warnInvalid();
                } else if (key == "TokenDropChance") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.tokenDropChance = d; else warnInvalid();
                } else if (key == "RareTokenRatio") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.rareTokenRatio = d; else warnInvalid();
                } else if (key == "CurrencyDropChance") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.currencyDropChance = d; else warnInvalid();
                } else if (key == "BossDropMultiplier") {
                    if (ParseDouble(val, d) && d >= 1.0 && d <= 10.0) c.bossDropMultiplier = d; else warnInvalid();
                } else if (key == "WorldDropEnabled") {
                    if (!ParseBool(val, c.worldDropEnabled)) warnInvalid();
                } else if (key == "WorldDropMinTier") {
                    if (ParseUint(val, u) && u <= 2) c.worldDropMinTier = static_cast<std::uint8_t>(u); else warnInvalid();
                } else if (key == "WorldDropMaxCount") {
                    if (ParseUint(val, u) && u >= 1 && u <= 64) c.worldDropMaxCount = u; else warnInvalid();
                } else if (key == "WorldDropReturnSeconds") {
                    if (ParseDouble(val, d) && d >= 5.0 && d <= 3600.0) c.worldDropReturnSeconds = d; else warnInvalid();
                } else if (key == "LootBeamEnabled") {
                    if (!ParseBool(val, c.lootBeamEnabled)) warnInvalid();
                } else if (key == "LootSoundEnabled") {
                    if (!ParseBool(val, c.lootSoundEnabled)) warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Spirit") {
                std::uint32_t u = 0;
                if (key == "SpiritBase") {
                    if (ParseUint(val, u) && u <= 2000) c.spiritBase = u; else warnInvalid();
                } else if (key == "SpiritMilestoneRewards") {
                    std::array<std::uint32_t, 4> rewards{};
                    if (ParseSpiritMilestoneRewards(val, rewards)) c.spiritMilestoneRewards = rewards; else warnInvalid();
                } else if (key == "SpiritPerMilestone") {
                    if (!warnedLegacySpirit) {
                        result.warnings.emplace_back("Ignored [Spirit] SpiritPerMilestone; use SpiritMilestoneRewards.");
                        warnedLegacySpirit = true;
                    }
                } else {
                    warnInvalid();
                }
            } else if (section == "Charms") {
                if (key == "EnableCharms") {
                    if (!ParseBool(val, c.enableCharms)) warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Monsters") {
                double d = 0.0;
                if (key == "EnableMonsterPromotion") {
                    if (!ParseBool(val, c.enableMonsterPromotion)) warnInvalid();
                } else if (key == "MagicMonsterChance") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.magicMonsterChance = d; else warnInvalid();
                } else if (key == "RareMonsterChance") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.rareMonsterChance = d; else warnInvalid();
                } else if (key == "UniqueDropChance") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.uniqueDropChance = d; else warnInvalid();
                } else if (key == "MonsterEsRatio") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 2.0) c.monsterEsRatio = d; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Maps") {
                std::uint32_t u = 0;
                double d = 0.0;
                if (key == "MapPanelKey") {
                    if (ParsePanelKey(val, u)) c.mapPanelKey = u; else warnInvalid();
                } else if (key == "MapDeathInterceptEnabled") {
                    if (!ParseBool(val, c.mapDeathInterceptEnabled)) warnInvalid();
                } else if (key == "MapBasePackCount") {
                    if (ParseUint(val, u) && u >= 1 && u <= 6) c.mapBasePackCount = u; else warnInvalid();
                } else if (key == "MapTravelTimeoutSec") {
                    if (ParseDouble(val, d) && d >= 5.0 && d <= 120.0) result.mapTravel.timeoutSec = d; else warnInvalid();
                } else if (key == "MapTravelArrivalRadius") {
                    if (ParseDouble(val, d) && d >= 64.0 && d <= 4096.0) result.mapTravel.arrivalRadius = d; else warnInvalid();
                } else if (key == "MapTravelMaxAttempts") {
                    if (ParseUint(val, u) && u >= 1 && u <= 5) result.mapTravel.maxAttempts = u; else warnInvalid();
                } else if (key == "MapFallMargin") {
                    if (ParseDouble(val, d) && d >= 128.0 && d <= 8192.0) result.mapTravel.fallMargin = d; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Reactions") {
                double d = 0.0;
                if (key == "SendSkillHitEvents") {
                    if (!ParseBool(val, c.sendSkillHitEvents)) warnInvalid();
                } else if (key == "SkillFlinchMinLifeRatio") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.skillFlinchMinLifeRatio = d; else warnInvalid();
                } else if (key == "SkillFlinchCooldownSec") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 10.0) c.skillFlinchCooldownSec = d; else warnInvalid();
                } else if (key == "SkillFlinchMagnitude") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.skillFlinchMagnitude = d; else warnInvalid();
                } else if (key == "HeavyStunStaggerMagnitude") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 1.0) c.heavyStunStaggerMagnitude = d; else warnInvalid();
                } else if (key == "SkillHitImpact") {
                    if (!ParseBool(val, c.hitImpact)) warnInvalid();
                } else if (key == "SkillHitJolt") {
                    if (!ParseBool(val, c.hitJolt)) warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Camera") {
                double d = 0.0;
                if (key == "ShakeScale") {
                    if (ParseDouble(val, d) && d >= 0.0 && d <= 2.0) c.cameraShakeScale = d; else warnInvalid();
                } else if (key == "FlurryCamera") {
                    if (const auto style = CameraStyleOf(val)) c.flurryCamera = *style; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Meta") {
                double d = 0.0;
                if (key == "CritEnergyNormalMult") {
                    if (ParseDouble(val, d) && d >= kMinCritEnergyMult && d <= kMaxCritEnergyMult) c.critEnergyNormalMult = d; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "Tooltip") {
                double number = 0;
                if (key == "Enable") {
                    if (!ParseBool(val, c.tooltipEnabled)) warnInvalid();
#ifdef POE_TOOLTIP_TEST_HOOKS
                } else if (key == "TestFailView") {
                    if (val == "panel" || val == "hud" || val == "tooltip" || val == "tooltip-js") c.tooltipTestFailView = val;
                    else warnInvalid();
#endif
                } else if (key == "Placement") {
                    using enum Config::TooltipPlacement;
                    c.tooltipPlacement = Auto;
                    if (val == "Card") c.tooltipPlacement = Card;
                    else if (val == "Row") c.tooltipPlacement = Row;
                    else if (val == "Fixed") c.tooltipPlacement = Fixed;
                    else if (val != "Auto") warnInvalid();
                } else if (key == "FixedAnchor") {
                    using enum Config::TooltipAnchor;
                    c.tooltipAnchor = TopRight;
                    if (val == "TopLeft") c.tooltipAnchor = TopLeft;
                    else if (val == "BottomLeft") c.tooltipAnchor = BottomLeft;
                    else if (val == "BottomRight") c.tooltipAnchor = BottomRight;
                    else if (val != "TopRight") warnInvalid();
                } else if (key == "FixedX" || key == "FixedY" || key == "MaxWidth") {
                    if (!ParseDouble(val, number) || !std::isfinite(number)) warnInvalid();
                    else if (key == "FixedX") c.tooltipFixedX = std::clamp(number, 0.0, 1920.0);
                    else if (key == "FixedY") c.tooltipFixedY = std::clamp(number, 0.0, 1080.0);
                    else c.tooltipMaxWidth = std::clamp(number, 160.0, 960.0);
                } else if (key == "Diagnostics") {
                    if (!ParseBool(val, c.tooltipDiagnostics)) warnInvalid();
                } else if (key == "DiagnosticsLayer") {
                    c.tooltipDiagnosticsLayer = val == "Popup" ? Config::TooltipLayer::Popup : Config::TooltipLayer::Hud;
                    if (val != "Hud" && val != "Popup") warnInvalid();
                } else {
                    warnInvalid();
                }
            } else if (section == "UI") {
                double d = 0.0;
                if (key == "AutoScale") {
                    if (!ParseBool(val, c.uiAutoScale)) warnInvalid();
                } else if (key == "ScaleMultiplier") {
                    if (ParseDouble(val, d) && d >= 0.5 && d <= 3.0) c.uiScaleMultiplier = d; else warnInvalid();
                } else if (key == "LayoutKey") {
                    std::uint32_t u = 0;
                    if (ParsePanelKey(val, u)) c.layoutKey = u; else warnInvalid();
                } else {
                    warnInvalid();
                }
            } else {
                // C-11: 알 수 없는 INI 섹션(오타 등)은 조용히 무시하지 않고 경고를 남긴다.
                result.warnings.emplace_back("Unknown INI section [" + section + "] for key " + std::string(key));
            }
        }

        // 한 키는 한 동작만 연다. 겹치면 앞의 것만 남긴다.
        const std::array<std::pair<const char*, std::uint32_t*>, 5> panelKeys = { {
            { "PanelKey", &result.config.panelKey }, { "TreePanelKey", &result.config.treePanelKey },
            { "GearPanelKey", &result.config.gearPanelKey }, { "MapPanelKey", &result.config.mapPanelKey },
            { "LayoutKey", &result.config.layoutKey } } };
        for (std::size_t later = 1; later < panelKeys.size(); ++later) {
            for (std::size_t first = 0; first < later; ++first) {
                if (*panelKeys[later].second != 0 && *panelKeys[later].second == *panelKeys[first].second) {
                    *panelKeys[later].second = 0;
                    result.warnings.push_back(std::string(panelKeys[later].first) + " repeats " + panelKeys[first].first + "; cleared it.");
                }
            }
        }

        if (result.config.act5Level > result.config.act10Level) {
            result.config.act10Level = result.config.act5Level;
            result.warnings.emplace_back("Act5Level exceeded Act10Level; clamped Act10Level to Act5Level.");
        }
        return result;
    }

    ConfigLoadResult LoadConfigFromFile(const std::filesystem::path& path)
    {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            ConfigLoadResult res;
            res.fileFound = false;
            return res;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        auto res = LoadConfigFromString(oss.str());
        res.fileFound = true;
        return res;
    }
}
