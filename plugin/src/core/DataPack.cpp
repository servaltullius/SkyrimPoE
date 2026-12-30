#include "core/DataPack.h"
#include "core/BuildGemRows.h"
#include "core/GemForms.h"
#include "core/PopularSupports.h"
#include "core/RulesPack.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <sstream>

namespace SkyrimPoE::Core
{
    namespace
    {
        GemKind ParseGemKind(const std::string& s)
        {
            if (s == "attack_channel") return GemKind::AttackChannel;
            if (s == "attack_melee") return GemKind::AttackMelee;
            if (s == "attack_projectile") return GemKind::AttackProjectile;
            if (s == "attack_bow") return GemKind::AttackBow;
            if (s == "trigger") return GemKind::Trigger;
            if (s == "spell") return GemKind::Spell;
            if (s == "support") return GemKind::Support;
            if (s == "aura") return GemKind::Aura;
            if (s == "herald") return GemKind::Herald;
            if (s == "guard") return GemKind::Guard;
            return GemKind::Unknown;
        }

        GemLevelData ParseLevelData(const nlohmann::json& j)
        {
            GemLevelData d;
            d.level = static_cast<std::uint8_t>(j.value("level", 1));
            d.levelRequirement = static_cast<std::uint8_t>(j.value("levelRequirement", 1));
            d.reqStr = j.value("reqStr", 0u);
            d.reqDex = j.value("reqDex", 0u);
            d.reqInt = j.value("reqInt", 0u);
            d.manaCost = j.value("manaCost", 0.0);
            d.manaMultiplier = j.value("manaMultiplier", 0.0);
            d.costMultiplier = j.value("costMultiplier", 1.0);
            d.attackSpeedMultiplier = j.value("attackSpeedMultiplier", 0.0);
            d.baseMultiplier = j.value("baseMultiplier", 1.0);
            d.damageEffectiveness = j.value("damageEffectiveness", 1.0);
            d.critChance = j.value("critChance", 0.0);
            d.cooldown = j.value("cooldown", 0.0);
            if (const auto cost = j.find("spiritCost"); cost != j.end()) {
                d.spiritCost = cost->get<std::uint32_t>();
            }
            if (j.contains("stats") && j["stats"].is_object()) {
                for (const auto& [k, v] : j["stats"].items()) {
                    if (v.is_number()) {
                        d.stats[k] = v.get<double>();
                    }
                }
            }
            return d;
        }

        std::uint8_t ParseNumericLevelKey(const std::string& levelStr, const std::string& id)
        {
            const auto numericLevel = std::stoi(levelStr);
            if (numericLevel < 1 || numericLevel > 255 || levelStr != std::to_string(numericLevel)) {
                throw std::runtime_error("Invalid gem level: " + id);
            }
            return static_cast<std::uint8_t>(numericLevel);
        }

        std::unordered_set<std::string> ParseBaseFlags(const nlohmann::json& statSet)
        {
            std::unordered_set<std::string> flags;
            const auto it = statSet.find("baseFlags");
            if (it == statSet.end() || it->is_null()) {
                return flags;
            }
            if (it->is_object()) {
                for (const auto& [flag, enabled] : it->items()) {
                    if (enabled.is_boolean() && enabled.get<bool>()) {
                        flags.insert(flag);
                    }
                }
            } else if (it->is_array()) {
                for (const auto& entry : *it) {
                    if (entry.is_string()) {
                        flags.insert(entry.get<std::string>());
                    }
                }
            }
            return flags;
        }

        std::unordered_map<std::string, double> ParseStatPairs(const nlohmann::json& owner, const char* field)
        {
            std::unordered_map<std::string, double> values;
            const auto it = owner.find(field);
            if (it == owner.end() || !it->is_array()) {
                return values;
            }
            for (const auto& stat : *it) {
                values[stat.at(0).get<std::string>()] += stat.at(1).get<double>();
            }
            return values;
        }

        std::vector<QualityStatLine> ParseQualityStats(const nlohmann::json& effect, const std::string& gemId)
        {
            std::vector<QualityStatLine> lines;
            const auto it = effect.find("qualityStats");
            if (it == effect.end()) return lines;
            const auto statSetCount = effect.at("statSets").size();
            for (const auto& stat : *it) {
                QualityStatLine line{ stat.at(0).get<std::string>(), stat.at(1).get<double>(), {} };
                if (stat.size() > 2) line.statSets = stat.at(2).get<std::vector<std::size_t>>();
                if (std::ranges::any_of(line.statSets, [&](std::size_t set) { return set >= statSetCount; })) {
                    throw std::runtime_error("Quality stat names a missing stat set: " + gemId);
                }
                lines.push_back(std::move(line));
            }
            return lines;
        }

        void AddStat(SkillStatSetDefinition& set, const std::string& key, double value)
        {
            const bool perLevel = std::ranges::any_of(set.levels, [&](const auto& row) { return row.second.stats.contains(key); });
            const bool constant = set.constantStats.contains(key) || !perLevel;
            if (constant) set.constantStats[key] += value;
            if (!constant || set.levelValuesIncludeConstants) {
                for (auto& [level, row] : set.levels) row.stats[key] += value;
            }
        }

        // 품질이 주는 값을 statSet에 더하고, 첫 statSet에서 만든 레벨 행의 스탯도 다시 만든다.
        template <class Effect>
        void AddQuality(Effect& effect, std::uint8_t quality)
        {
            bool changed = false;
            for (const auto& line : effect.qualityStats) {
                const double value = line.At(quality);
                if (value == 0.0) continue;
                changed = true;
                for (std::size_t i = 0; i < effect.statSets.size(); ++i) {
                    if (line.statSets.empty() || std::ranges::find(line.statSets, i) != line.statSets.end()) {
                        AddStat(effect.statSets[i], line.key, value);
                    }
                }
            }
            if (!changed || effect.statSets.empty()) return;
            for (auto& [level, row] : effect.levels) row.stats = effect.statSets.front().BuildEffectiveStats(level);
        }

        SkillStatSetDefinition ParseGen1StatSet(
            const nlohmann::json& ssJson,
            const std::string& gemId,
            const std::string& condition)
        {
            SkillStatSetDefinition ss;
            ss.index = ssJson.at("index").get<std::uint32_t>();
            ss.label = ssJson.value("label", std::string{});
            ss.condition = condition;
            ss.levelValuesIncludeConstants = ssJson.value("levelValuesIncludeConstants", false);
            ss.baseFlags = ParseBaseFlags(ssJson);
            ss.constantStats = ParseStatPairs(ssJson, "constantStats");
            ss.baseEffectiveness = ssJson.value("baseEffectiveness", 1.0);
            ss.incrementalEffectiveness = ssJson.value("incrementalEffectiveness", 0.0);
            ss.damageIncrementalEffectiveness = ssJson.value("damageIncrementalEffectiveness", 0.0);

            const auto& statNames = ssJson.at("stats");
            for (const auto& [levelStr, statRow] : ssJson.at("levels").items()) {
                StatSetLevelData lvData;
                lvData.level = ParseNumericLevelKey(levelStr, gemId);
                if (const auto bm = statRow.find("baseMultiplier"); bm != statRow.end() && bm->is_number()) {
                    lvData.baseMultiplier = bm->get<double>();
                }
                if (const auto cc = statRow.find("critChance"); cc != statRow.end() && cc->is_number()) {
                    lvData.critChance = cc->get<double>();
                }
                if (const auto interp = statRow.find("statInterpolation"); interp != statRow.end() && interp->is_array()) {
                    for (const auto& mode : *interp) {
                        if (!mode.is_number_integer() || mode.get<int>() != 1) {
                            throw std::runtime_error(
                                "Unsupported statInterpolation in " + gemId + " (see PoB CalcTools.lua:161-190)");
                        }
                    }
                }
                const auto& vals = statRow.at("values");
                if (vals.size() > statNames.size()) {
                    throw std::runtime_error("Too many stats: " + gemId);
                }
                // PoB Modules/CalcTools.lua:158-201: 값이 없는 플래그 스탯은 1로 두고, 반복 키는 누적한다.
                for (std::size_t i = 0; i < statNames.size(); ++i) {
                    double statValue = 1.0;
                    if (i < vals.size() && !vals.at(i).is_null()) {
                        if (!vals.at(i).is_number()) {
                            throw std::runtime_error("Non-numeric stat value: " + gemId);
                        }
                        statValue = vals.at(i).get<double>();
                    }
                    lvData.stats[statNames.at(i).get<std::string>()] += statValue;
                }
                ss.levels.emplace(lvData.level, std::move(lvData));
            }
            return ss;
        }

        std::unordered_map<std::uint8_t, GemLevelData> ParseGen1EffectLevels(
            const nlohmann::json& effectJson,
            const SkillStatSetDefinition* primaryStatSet,
            bool isSupport,
            bool requireSpellMana,
            bool requireBaseStatRow,
            const std::string& id,
            bool requireChannelRate = false)
        {
            std::unordered_map<std::uint8_t, GemLevelData> levels;
            for (const auto& [levelStr, row] : effectJson.at("levels").items()) {
                auto values = ParseLevelData(row);
                values.level = ParseNumericLevelKey(levelStr, id);
                const auto& requirements = row.at("requirements");
                values.reqStr = requirements.at("reqStr").get<std::uint32_t>();
                values.reqDex = requirements.at("reqDex").get<std::uint32_t>();
                values.reqInt = requirements.at("reqInt").get<std::uint32_t>();
                if (const auto cost = row.find("cost"); cost != row.end()) {
                    values.manaCost = cost->value("Mana", 0.0);
                    if (const auto rate = cost->find("ManaPercentPerMinute"); rate != cost->end()) {
                        if (id != "gem.ManaTempest" || cost->size() != 1 || !rate->is_number_integer() ||
                            *rate <= 0 || *rate > std::numeric_limits<std::uint32_t>::max()) {
                            throw std::runtime_error("Invalid ManaPercentPerMinute: " + id);
                        }
                        values.manaPercentPerMinute = rate->get<double>();
                    }
                    if (const auto rate = cost->find("ManaPerMinute"); rate != cost->end()) {
                        if (!requireChannelRate || (id != "gem.Cyclone" && cost->size() != 1) ||
                            !rate->is_number_integer() || *rate <= 0 ||
                            *rate > std::numeric_limits<std::uint32_t>::max()) {
                            throw std::runtime_error("Invalid ManaPerMinute at level " + levelStr + ": " + id);
                        }
                        values.manaCostPerMinute = rate->get<std::uint32_t>();
                    }
                }
                if (requireChannelRate && (!values.manaCostPerMinute || !(values.attackSpeedMultiplier > -100.0))) {
                    throw std::runtime_error("Missing channel rate or invalid speed at level " + levelStr + ": " + id);
                }
                if (requireSpellMana && !(id == "gem.ManaTempest" ? values.manaPercentPerMinute > 0 : values.manaCost > 0.0)) {
                    throw std::runtime_error("Ready spell has no mana cost at level " + levelStr + ": " + id);
                }
                if (row.contains("spiritReservationFlat")) {
                    const auto flatSpirit = row.at("spiritReservationFlat").get<std::uint32_t>();
                    if (isSupport) {
                        values.spiritReservationAddition = flatSpirit;
                    } else {
                        values.spiritCost = flatSpirit;
                    }
                }
                if (primaryStatSet) {
                    const auto statIt = primaryStatSet->levels.find(values.level);
                    if (requireBaseStatRow && statIt == primaryStatSet->levels.end()) {
                        throw std::runtime_error("Ready gem has no base stat row at level " + levelStr + ": " + id);
                    }
                    values.stats = primaryStatSet->BuildEffectiveStats(values.level);
                    if (statIt != primaryStatSet->levels.end()) {
                        if (statIt->second.baseMultiplier.has_value()) {
                            values.baseMultiplier = *statIt->second.baseMultiplier;
                        }
                        if (statIt->second.critChance.has_value()) {
                            values.critChance = *statIt->second.critChance;
                        }
                    }
                }
                levels.emplace(values.level, std::move(values));
            }
            if (!levels.contains(1)) {
                throw std::runtime_error("Missing level one: " + id);
            }
            return levels;
        }

        template<class Effect>
        bool CheckBuildEffect(const Effect& effect, const BuildGemEffect& expected,
            const nlohmann::json& raw, unsigned levels)
        {
            if (raw.at("grantedEffectId").get_ref<const std::string&>() != expected.effect || raw.at("support") != expected.support ||
                effect.statSets.size() != expected.sets || effect.levels.size() != levels) return false;
            for (unsigned n = 0; n < expected.sets; ++n) {
                const auto& set = effect.statSets[n];
                // Set 1 belongs to the ammo. The projectile keeps the client indices 2 and 3.
                const auto firstIndex = expected.effect == "IncendiaryShotPlayer" ? 2u : 1u;
                if (set.index != n + firstIndex || set.levels.size() != levels) return false;
                for (std::uint8_t i = 1; i <= levels; ++i) if (!set.levels.contains(i)) return false;
            }
            for (std::uint8_t i = 1; i <= levels; ++i) {
                if (!effect.levels.contains(i)) return false;
                const auto& row = effect.levels.at(i);
                const auto& jsonRow = raw.at("levels").at(std::to_string(i));
                if (!row.levelRequirement || jsonRow.at("levelRequirement") != row.levelRequirement) return false;
                const auto& req = jsonRow.at("requirements");
                if (req.at("reqStr") != row.reqStr || req.at("reqDex") != row.reqDex || req.at("reqInt") != row.reqInt)
                    return false;
                // An explicit zero on the triggered pillar is different from a missing cost or
                // a charge for a second activation. Validate the raw key as well as the value.
                const bool flat = expected.rate == GemRate::Mana || expected.rate == GemRate::FreeTriggeredMana;
                if (flat != (jsonRow.contains("cost") && jsonRow.at("cost").contains("Mana"))) return false;
                if (flat && (jsonRow.at("cost").size() != 1 ||
                    (expected.rate == GemRate::FreeTriggeredMana && row.manaCost != 0.0))) return false;
                if ((row.manaCost > 0) != (expected.rate == GemRate::Mana) ||
                    (row.manaCostPerMinute != 0) != (expected.rate == GemRate::ManaPerMinute) ||
                    (row.manaPercentPerMinute > 0) != (expected.rate == GemRate::ManaPercentPerMinute) ||
                    (row.spiritCost.value_or(0) != 0) != (expected.rate == GemRate::Spirit)) return false;
                if (expected.support && (!(row.costMultiplier > 0) || !jsonRow.contains("manaMultiplier") ||
                    !jsonRow.contains("costMultiplier") || std::abs(row.costMultiplier * 100 - (100 + row.manaMultiplier)) > 1e-8))
                    return false;
            }
            return true;
        }

        bool ValidateBuildGem(const nlohmann::json& gem, const SkillEffectDefinition& def)
        {
            const auto first = std::ranges::find(kBuildEffects, def.id, &BuildGemEffect::id);
            if (first == std::end(kBuildEffects)) return false;
            const unsigned levels = def.isSupport ? 1 : 40;
            const auto grade = def.id == "sup.Rage3" ? "III" : "II";
            const auto& effects = gem.at("effects");
            const auto& source = gem.at("source");
            const auto kind = gem.at("gemType").get<std::string>();
            const bool reserved = def.kind == GemKind::Aura || def.kind == GemKind::Herald || def.kind == GemKind::Trigger;
            if (source.at("grantedEffectId").get_ref<const std::string&>() != first->effect || def.isSupport != first->support ||
                def.naturalMaxLevel != (def.isSupport ? 1u : kMaxGemLevel) || gem.at("calculationLevelCount") != levels ||
                !def.craftingTier || def.color < 1 || def.color > 4 || def.name.empty() ||
                std::ranges::none_of(def.requiredAttributes, [](bool v) { return v; }) ||
                (def.isSupport ? kind != "Support" || def.gemFamily.empty() || gem.at("displayGrade") != grade ||
                    def.effectText.empty() || (def.requireSkillTypes.empty() && def.id != "sup.Efficiency2") :
                    reserved ? kind != "Buff" || !def.skillTypes.contains("HasReservation") :
                    !def.skillTypes.contains(kind)) ||
                (def.id == "sup.Efficiency2" && def.excludeSkillTypes != std::vector<std::string>{"Persistent"}) ||
                (def.id == "gem.Blasphemy" && def.levels.at(1).GetStat("blasphemy_base_spirit_reservation_per_socketed_curse") <= 0))
                throw std::runtime_error("Invalid build gem metadata: " + def.id);
            const auto count = static_cast<std::size_t>(std::ranges::count(kBuildEffects, def.id, &BuildGemEffect::id));
            if (effects.size() != count || def.additionalEffects.size() + 1 != count ||
                !CheckBuildEffect(def, *first, effects.at(0), levels))
                throw std::runtime_error("Invalid primary build effect: " + def.id);
            for (std::size_t i = 1; i < count; ++i) {
                if (first[i].id != def.id || !CheckBuildEffect(def.additionalEffects[i - 1], first[i], effects.at(i), levels))
                    throw std::runtime_error("Invalid secondary build effect: " + def.id);
            }
            return true;
        }

        // The client-only rows are complete through level 40. A missing row must
        // not silently inherit a different cost or an adjacent effect's damage.
        void ValidateClientGem(const nlohmann::json& gem, const SkillEffectDefinition& def)
        {
            const auto& id = def.id;
            if (!GemForms::DevelopmentOnly(id) || ValidateBuildGem(gem, def)) return;
            const bool sword = id == "gem.Engage" || id == "gem.Eviscerate" || id == "gem.Sandblast";
            const bool spell = id == "gem.FrostBomb" || id == "gem.ElementalWeakness";
            const bool cry = id == "gem.InfernalCry" || id == "gem.WhispersOfTheDamned";
            const bool buff = id == "gem.WindDancer" || id == "gem.GhostDance";
            const bool snipe = id == "gem.Snipe";
            const bool mark = id == "gem.FreezingMark";
            if (!def.isSupport && !sword && !spell && !cry && !buff && !snipe && !mark) return;

            const auto& primary = gem.at("effects").at(0);
            const auto& types = def.skillTypes;
            const auto& source = gem.at("source");
            const auto expectedType = def.isSupport ? "Support" : spell ? "Spell" : cry ? "Warcry" :
                buff ? "Buff" : mark ? "Mark" : "Attack";
            const auto setCount = snipe ? 3u : (id == "gem.Engage" || id == "gem.Sandblast") ? 2u : 1u;
            const auto levelCount = def.isSupport ? 1u : 40u;
            if (source.at("grantedEffectId") != primary.at("grantedEffectId") ||
                gem.at("gemType") != expectedType || primary.at("support") != def.isSupport ||
                def.naturalMaxLevel != (def.isSupport ? 1u : kMaxGemLevel) ||
                gem.at("calculationLevelCount") != levelCount || !def.craftingTier || def.color < 1 || def.color > 4 ||
                std::ranges::none_of(def.requiredAttributes, [](bool needed) { return needed; }) ||
                (!def.isSupport && !types.contains(expectedType)) ||
                (spell && !types.contains("Area")) || (buff && (!def.persistentBuff || !types.contains("HasReservation"))) ||
                (sword && (!types.contains("Melee") ||
                    def.weaponTypes != std::unordered_set<std::string>{ "One Hand Sword", "Two Hand Sword" })) ||
                (snipe && (!types.contains("Channel") || !types.contains("Bow") ||
                    def.weaponTypes != std::unordered_set<std::string>{ "Bow" })) ||
                (def.isSupport && (def.gemFamily.empty() || def.requireSkillTypes.empty() ||
                    gem.at("displayGrade") != "II" || def.effectText.empty()))) {
                throw std::runtime_error("Invalid client gem metadata: " + id);
            }

            const auto complete = [levelCount](const auto& effect, std::size_t count) {
                if (effect.levels.size() != levelCount || effect.statSets.size() != count) return false;
                for (std::size_t i = 0; i < count; ++i) {
                    const auto& set = effect.statSets[i];
                    if (set.index != i + 1 || set.levels.size() != levelCount) return false;
                    for (std::uint8_t lv = 1; lv <= levelCount; ++lv) {
                        if (!set.levels.contains(lv) || !effect.levels.contains(lv)) return false;
                    }
                }
                return true;
            };
            if (!complete(def, setCount)) throw std::runtime_error("Incomplete client gem: " + id);
            for (const auto& [level, row] : def.levels) {
                const auto& raw = primary.at("levels").at(std::to_string(level));
                const auto& req = raw.at("requirements");
                if (raw.at("levelRequirement") != row.levelRequirement || row.levelRequirement == 0 ||
                    req.at("reqStr") != row.reqStr || req.at("reqDex") != row.reqDex || req.at("reqInt") != row.reqInt ||
                    (buff && !row.spiritCost.value_or(0)) ||
                    (!buff && !snipe && !def.isSupport && !(row.manaCost > 0)) ||
                    (def.isSupport && (!(row.costMultiplier > 0) || !raw.contains("manaMultiplier") ||
                        !raw.contains("costMultiplier") ||
                        std::abs(row.costMultiplier * 100 - (100 + row.manaMultiplier)) > 1e-8))) {
                    throw std::runtime_error("Invalid client gem requirements or costs: " + id);
                }
            }

            const char* triggered = id == "gem.WindDancer" ? "TriggeredWindDancerPlayer" :
                id == "gem.InfernalCry" ? "InfernalCryCorpseExplosionPlayer" : nullptr;
            if (def.additionalEffects.size() != (triggered ? 1u : 0u))
                throw std::runtime_error("Invalid client gem effect count: " + id);
            if (triggered) {
                const auto& attack = def.additionalEffects.front();
                if (attack.grantedEffectId != triggered || attack.isSupport || !complete(attack, 1) ||
                    !attack.skillTypes.contains("Triggered") || !attack.skillTypes.contains("Attack") ||
                    !attack.skillTypes.contains("Hit") || !attack.skillTypes.contains("Area") ||
                    attack.weaponTypes != def.weaponTypes) {
                    throw std::runtime_error("Invalid triggered attack: " + id);
                }
            }
        }

        std::unordered_map<std::string, SkillEffectDefinition> ParseGen1Gems(const nlohmann::json& gems, bool channelRates)
        {
            if (!gems.is_object() || gems.size() != GemForms::kContentKeys.size() + (channelRates ? GemForms::kDevelopmentKeys.size() : 0u) ||
                !std::ranges::all_of(GemForms::kDevelopmentKeys, [&](const auto& key) { return gems.contains(key.contentId) == channelRates; })) {
                throw std::runtime_error("Invalid generation-one gem catalog");
            }
            std::unordered_map<std::string, SkillEffectDefinition> nextGems;
            for (const auto& [id, gem] : gems.items()) {
                const auto* key = GemForms::FindContent(id);
                if (!key || gem.at("contentId") != id || gem.at("ready") != key->ready ||
                    gem.at("shape") != "S" + std::to_string(static_cast<int>(key->execution) + 1)) {
                    throw std::runtime_error("Gem catalog and form table disagree: " + id);
                }

                const auto& effectsJson = gem.at("effects");
                if (!effectsJson.is_array() || effectsJson.empty()) {
                    throw std::runtime_error("Gem has no effects: " + id);
                }
                const auto& primaryEffect = effectsJson.at(0);
                if (!primaryEffect.at("statSets").is_array() || primaryEffect.at("statSets").empty()) {
                    throw std::runtime_error("Gem has no stat sets: " + id);
                }

                std::unordered_map<std::string, std::string> effectConditions;
                std::unordered_map<std::string, std::unordered_map<std::uint32_t, std::string>> statSetConditions;
                if (const auto refs = gem.find("references"); refs != gem.end() && refs->is_array()) {
                    for (const auto& ref : *refs) {
                        const auto condition = ref.value("condition", std::string{});
                        if (condition.empty() || !ref.contains("grantedEffectId")) {
                            continue;
                        }
                        const auto effId = ref.at("grantedEffectId").get<std::string>();
                        if (ref.contains("statSet") && ref["statSet"].is_number_unsigned()) {
                            statSetConditions[effId][ref["statSet"].get<std::uint32_t>()] = condition;
                        } else {
                            effectConditions[effId] = condition;
                        }
                    }
                }

                SkillEffectDefinition def;
                def.id = id;
                def.name = gem.at("nameKo").get<std::string>();
                def.helpText = gem.value("helpKo", std::string{});
                def.effectText = gem.value("effectKo", std::string{});
                def.qualityHelpText = gem.value("qualityHelpKo", std::string{});
                def.color = primaryEffect.value("color", std::uint8_t{});
                def.castTime = primaryEffect.value("castTime", 0.0);
                def.isSupport = key->execution == GemForms::GemExecution::S11;
                if (const auto weights = gem.find("attributeMultipliers"); weights != gem.end()) {
                    def.requiredAttributes = { weights->value("reqStr", 0.0) > 0.0, weights->value("reqDex", 0.0) > 0.0,
                        weights->value("reqInt", 0.0) > 0.0 };
                }

                const auto& sourceMeta = gem.at("source");
                if (const auto fam = sourceMeta.find("gemFamily"); fam != sourceMeta.end() && fam->is_string()) {
                    def.gemFamily = fam->get<std::string>();
                }
                if (const auto tierIt = sourceMeta.find("Tier"); tierIt != sourceMeta.end() && !tierIt->is_null()) {
                    if (!tierIt->is_number_integer() || tierIt->get<std::int64_t>() < 0) {
                        throw std::runtime_error("Invalid crafting Tier: " + id);
                    }
                    def.craftingTier = tierIt->get<std::uint32_t>();
                }
                const auto natMax = gem.at("naturalMaxLevel").get<std::int64_t>();
                if (natMax < 1 || natMax > 255) {
                    throw std::runtime_error("Invalid naturalMaxLevel: " + id);
                }
                def.naturalMaxLevel = static_cast<std::uint8_t>(natMax);
                if (const auto tags = gem.find("tags"); tags != gem.end() && tags->is_array()) {
                    const auto has = [&](const char* name) { return std::ranges::find(*tags, name) != tags->end(); };
                    def.repeatable = has("repeatable");
                    def.coldTag = has("cold");
                    def.chaosTag = has("chaos");
                    def.persistentBuff = has("persistent") && (has("buff") || id == "gem.SkeletalStormMage");
                }

                const auto type = gem.at("gemType").get<std::string>();
                if (def.isSupport) def.kind = GemKind::Support;
                else if (type == "Spell") def.kind = GemKind::Spell;
                else if (key->execution == GemForms::GemExecution::S4 || key->execution == GemForms::GemExecution::S5) def.kind = GemKind::AttackMelee;
                else if (key->execution == GemForms::GemExecution::S6) def.kind = GemKind::AttackProjectile;
                else if (key->execution == GemForms::GemExecution::S7) def.kind = GemKind::AttackBow;
                else if (key->execution == GemForms::GemExecution::S12) def.kind = GemKind::AttackChannel;
                else if (key->execution == GemForms::GemExecution::S8) def.kind = GemKind::Aura;
                else if (key->execution == GemForms::GemExecution::S9) def.kind = GemKind::Herald;
                else if (key->execution == GemForms::GemExecution::S10) def.kind = GemKind::Trigger;
                else if (key->execution == GemForms::GemExecution::S13) def.kind = GemKind::Power;
                // 실행 종류가 아직 정해지지 않은 젬은 준비 상태가 될 수 없다(장착 판정이 Unknown을 보조 젬처럼 거절함).
                if (key->ready && def.kind == GemKind::Unknown) {
                    throw std::runtime_error("Ready gem has no runtime kind: " + id);
                }
                def.skillTypes = primaryEffect.at("skillTypes").get<std::unordered_set<std::string>>();
                def.requireSkillTypes = primaryEffect.value("requireSkillTypes", std::vector<std::string>{});
                def.excludeSkillTypes = primaryEffect.value("excludeSkillTypes", std::vector<std::string>{});
                def.addSkillTypes = primaryEffect.value("addSkillTypes", std::vector<std::string>{});
                def.weaponTypes = primaryEffect.value("weaponTypes", std::unordered_set<std::string>{});

                const auto primaryId = primaryEffect.at("grantedEffectId").get<std::string>();
                const auto primaryConds = statSetConditions.find(primaryId);
                for (const auto& ssJson : primaryEffect.at("statSets")) {
                    const auto ssIndex = ssJson.at("index").get<std::uint32_t>();
                    std::string cond;
                    if (primaryConds != statSetConditions.end()) {
                        if (const auto cit = primaryConds->second.find(ssIndex); cit != primaryConds->second.end()) {
                            cond = cit->second;
                        }
                    }
                    def.statSets.push_back(ParseGen1StatSet(ssJson, id, cond));
                }
                def.constantStats = def.statSets.front().constantStats;
                def.qualityStats = ParseQualityStats(primaryEffect, id);
                def.levels = ParseGen1EffectLevels(
                    primaryEffect,
                    &def.statSets.front(),
                    def.isSupport,
                    key->ready && def.kind == GemKind::Spell,
                    key->ready,
                    id,
                    channelRates && (id == "gem.Cyclone" || id == "gem.Snipe" ||
                        id == "gem.ResonatingShield" || id == "gem.BladeVortex"));

                for (std::size_t idx = 1; idx < effectsJson.size(); ++idx) {
                    const auto& effJson = effectsJson.at(idx);
                    AdditionalSkillEffectDefinition addEff;
                    addEff.grantedEffectId = effJson.at("grantedEffectId").get<std::string>();
                    if (const auto cit = effectConditions.find(addEff.grantedEffectId); cit != effectConditions.end()) {
                        addEff.condition = cit->second;
                    }
                    addEff.isSupport = effJson.value("support", false);
                    addEff.castTime = effJson.value("castTime", 0.0);
                    addEff.skillTypes = effJson.at("skillTypes").get<std::unordered_set<std::string>>();
                    addEff.requireSkillTypes = effJson.value("requireSkillTypes", std::vector<std::string>{});
                    addEff.excludeSkillTypes = effJson.value("excludeSkillTypes", std::vector<std::string>{});
                    addEff.addSkillTypes = effJson.value("addSkillTypes", std::vector<std::string>{});
                    addEff.weaponTypes = effJson.value("weaponTypes", std::unordered_set<std::string>{});

                    const auto effConds = statSetConditions.find(addEff.grantedEffectId);
                    for (const auto& ssJson : effJson.at("statSets")) {
                        const auto ssIndex = ssJson.at("index").get<std::uint32_t>();
                        std::string cond;
                        if (effConds != statSetConditions.end()) {
                            if (const auto sit = effConds->second.find(ssIndex); sit != effConds->second.end()) {
                                cond = sit->second;
                            }
                        }
                        addEff.statSets.push_back(ParseGen1StatSet(ssJson, id, cond));
                    }
                    addEff.qualityStats = ParseQualityStats(effJson, id);
                    const auto* addPrimarySet = addEff.statSets.empty() ? nullptr : &addEff.statSets.front();
                    addEff.levels = ParseGen1EffectLevels(
                        effJson, addPrimarySet, addEff.isSupport, false, false, id);
                    def.additionalEffects.push_back(std::move(addEff));
                }

                ValidateClientGem(gem, def);
                if (id == "gem.HailstormRounds") {
                    const auto* attack = def.FindAdditionalEffect("HailstormRoundsPlayer");
                    if (primaryId != "HailstormRoundsAmmoPlayer" || !attack || !attack->FindStatSet(2) ||
                        !attack->skillTypes.contains("Rain") || !attack->skillTypes.contains("CrossbowSkill") ||
                        attack->weaponTypes != std::unordered_set<std::string>{"Crossbow"} ||
                        attack->levels.size() != def.levels.size())
                        throw std::runtime_error("Invalid Hailstorm Rounds effects");
                }
                if (def.skillTypes.contains("CrossbowAmmoSkill")) {
                    if (def.additionalEffects.size() != 1) throw std::runtime_error("Invalid crossbow gem effects: " + id);
                    const auto& attack = def.additionalEffects.front();
                    if (!attack.skillTypes.contains("CrossbowSkill") || !attack.FindStatSet(2) ||
                        attack.weaponTypes != std::unordered_set<std::string>{"Crossbow"} || attack.levels.size() != def.levels.size())
                        throw std::runtime_error("Invalid crossbow gem effects: " + id);
                    // Supports and input checks concern the damaging release, not the free load action.
                    def.skillTypes = attack.skillTypes;
                    def.weaponTypes = attack.weaponTypes;
                }
                nextGems.emplace(id, std::move(def));
            }
            return nextGems;
        }

        template <class LevelEntry>
        const LevelEntry* LookupLevelWithFallback(
            const std::unordered_map<std::uint8_t, LevelEntry>& levels,
            std::uint8_t targetLevel)
        {
            if (levels.empty()) {
                return nullptr;
            }
            if (const auto it = levels.find(targetLevel); it != levels.end()) {
                return &it->second;
            }
            const LevelEntry* bestBelow = nullptr;
            const LevelEntry* lowest = nullptr;
            for (const auto& [k, v] : levels) {
                if (!lowest || k < lowest->level) {
                    lowest = &v;
                }
                if (k <= targetLevel && (!bestBelow || k > bestBelow->level)) {
                    bestBelow = &v;
                }
            }
            return bestBelow ? bestBelow : lowest;
        }

        std::size_t ClampLevelIndex(std::uint32_t level, std::size_t size) noexcept
        {
            if (size == 0) {
                return 0;
            }
            if (level <= 1) {
                return 0;
            }
            const auto idx = static_cast<std::size_t>(level - 1);
            return std::min(idx, size - 1);
        }
        bool ContainsAsciiInsensitive(std::string_view haystack, std::string_view needle) noexcept
        {
            if (needle.empty()) {
                return true;
            }
            if (haystack.size() < needle.size()) {
                return false;
            }
            for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
                bool match = true;
                for (std::size_t j = 0; j < needle.size(); ++j) {
                    const auto a = static_cast<unsigned char>(haystack[i + j]);
                    const auto b = static_cast<unsigned char>(needle[j]);
                    if (std::tolower(a) != std::tolower(b)) {
                        match = false;
                        break;
                    }
                }
                if (match) {
                    return true;
                }
            }
            return false;
        }
    }

    bool IsInfusionStatSetCondition(std::string_view condition) noexcept
    {
        return !condition.empty() &&
            (ContainsAsciiInsensitive(condition, "infusion") || ContainsAsciiInsensitive(condition, "infused"));
    }

    bool LeavesChilledGround(std::string_view condition) noexcept
    {
        return IsInfusionStatSetCondition(condition) && ContainsAsciiInsensitive(condition, "chilled ground");
    }

    std::optional<InfusionKind> InfusionKindOfCondition(std::string_view condition) noexcept
    {
        if (!IsInfusionStatSetCondition(condition)) return std::nullopt;
        if (ContainsAsciiInsensitive(condition, "fire infusion") || ContainsAsciiInsensitive(condition, "fire-infused"))
            return InfusionKind::Fire;
        if (ContainsAsciiInsensitive(condition, "cold infusion") || ContainsAsciiInsensitive(condition, "cold-infused"))
            return InfusionKind::Cold;
        if (ContainsAsciiInsensitive(condition, "lightning infusion") || ContainsAsciiInsensitive(condition, "lightning-infused"))
            return InfusionKind::Lightning;
        return std::nullopt;
    }

    DamageSourceRole ClassifyStatSetRole(std::uint32_t statSetIndex, std::string_view condition) noexcept
    {
        if (statSetIndex == 1 && condition.empty()) {
            return DamageSourceRole::Primary;
        }
        if (IsInfusionStatSetCondition(condition)) {
            if (ContainsAsciiInsensitive(condition, "explosion consumes")) return DamageSourceRole::InfusedFirebolts;
            if (ContainsAsciiInsensitive(condition, "lodged in enemies")) return DamageSourceRole::InfusedLodged;
            if (ContainsAsciiInsensitive(condition, "orb dissipates")) return DamageSourceRole::InfusedDissipation;
            if (ContainsAsciiInsensitive(condition, "along the path")) return DamageSourceRole::InfusedPathGround;
            // 문구 전체가 소모 조건이면 그 statSet이 시전 자체를 대신한다. 모르는 문구는 Secondary로 남아 실행하지 않는다.
            return ContainsAsciiInsensitive(condition, "consuming a") ? DamageSourceRole::InfusedCast : DamageSourceRole::Secondary;
        }
        if (ContainsAsciiInsensitive(condition, "on projectile impact")) {
            return DamageSourceRole::OnProjectileImpact;
        }
        if (ContainsAsciiInsensitive(condition, "on terrain collision")) {
            return DamageSourceRole::OnTerrainCollision;
        }
        if (ContainsAsciiInsensitive(condition, "consuming shock")) {
            return DamageSourceRole::ConsumedShock;
        }
        if (ContainsAsciiInsensitive(condition, "consuming ignite")) {
            return DamageSourceRole::ConsumedIgnite;
        }
        if (ContainsAsciiInsensitive(condition, "chilled or frozen")) {
            return DamageSourceRole::OnChilledOrFrozenHit;
        }
        return DamageSourceRole::Secondary;
    }

    double GemLevelData::GetStat(const std::string& key, double fallback) const
    {
        const auto it = stats.find(key);
        return it == stats.end() ? fallback : it->second;
    }

    double StatSetLevelData::GetStat(const std::string& key, double fallback) const
    {
        const auto it = stats.find(key);
        return it == stats.end() ? fallback : it->second;
    }

    double QualityStatLine::At(std::uint8_t quality) const noexcept
    {
        // 원본 표는 천분율 정수이고, 품질을 곱한 뒤 1 미만은 버린다(PoB CalcTools.lua:161-176).
        return static_cast<double>(std::llround(perQuality * 1000.0) * quality / 1000);
    }

    const StatSetLevelData* SkillStatSetDefinition::GetLevel(std::uint8_t lv) const
    {
        return LookupLevelWithFallback(levels, std::max<std::uint8_t>(lv, 1));
    }

    double SkillStatSetDefinition::GetConstantStat(const std::string& key, double fallback) const
    {
        const auto it = constantStats.find(key);
        return it == constantStats.end() ? fallback : it->second;
    }

    std::unordered_map<std::string, double> SkillStatSetDefinition::BuildEffectiveStats(std::uint8_t lv) const
    {
        std::unordered_map<std::string, double> merged;
        if (const auto* row = GetLevel(lv)) {
            merged = row->stats;
        }
        if (!levelValuesIncludeConstants) {
            for (const auto& [k, v] : constantStats) {
                merged[k] += v;
            }
        }
        return merged;
    }

    double SkillStatSetDefinition::GetEffectiveStat(std::uint8_t lv, const std::string& key, double fallback) const
    {
        bool found = false;
        double sum = 0.0;
        if (const auto* row = GetLevel(lv)) {
            if (const auto it = row->stats.find(key); it != row->stats.end()) {
                sum += it->second;
                found = true;
            }
        }
        if (!levelValuesIncludeConstants) {
            if (const auto it = constantStats.find(key); it != constantStats.end()) {
                sum += it->second;
                found = true;
            }
        }
        return found ? sum : fallback;
    }

    bool SkillStatSetDefinition::HasEffectiveStat(std::uint8_t lv, const std::string& key) const
    {
        if (const auto* row = GetLevel(lv); row && row->stats.contains(key)) {
            return true;
        }
        return !levelValuesIncludeConstants && constantStats.contains(key);
    }

    const GemLevelData* AdditionalSkillEffectDefinition::GetLevel(std::uint8_t lv) const
    {
        return LookupLevelWithFallback(levels, std::max<std::uint8_t>(lv, 1));
    }

    const SkillStatSetDefinition* AdditionalSkillEffectDefinition::FindStatSet(std::uint32_t index) const
    {
        for (const auto& ss : statSets) {
            if (ss.index == index) {
                return &ss;
            }
        }
        return nullptr;
    }

    const GemLevelData* SkillEffectDefinition::GetLevel(std::uint8_t lv) const
    {
        const auto clamped = std::clamp<std::uint8_t>(lv, 1, static_cast<std::uint8_t>(kMaxGemLevel));
        return LookupLevelWithFallback(levels, clamped);
    }

    std::uint8_t SkillEffectDefinition::CalculationLevel(
        std::uint8_t natural, const SkillLevelBonuses& bonuses) const
    {
        // 선택 하나의 보너스는 혼합 요구치에도 한 번뿐이다. 보조와 요구치 없는 부여 효과는 제외한다.
        if (isSupport || natural == 0 || natural > kMaxGemLevel) return natural;
        int bonus = 0;
        for (std::size_t i = 0; i < requiredAttributes.size(); ++i) {
            if (requiredAttributes[i]) bonus = std::max(bonus, bonuses.attributes[i]);
        }
        bonus += (coldTag ? bonuses.cold : 0) + (chaosTag ? bonuses.chaos : 0);
        if (bonus == 0 || !levels.contains(natural)) return natural;
        const int target = natural + std::min(bonus, 40 - natural);
        auto result = natural;
        for (int n = natural + 1; n <= target; ++n) {
            const auto candidate = static_cast<std::uint8_t>(n);
            const auto available = [&](const auto& effect) {
                return effect.levels.contains(candidate) && std::ranges::all_of(effect.statSets, [&](const auto& ss) {
                    return ss.levels.empty() || ss.levels.contains(candidate);
                });
            };
            if (!available(*this) || !std::ranges::all_of(additionalEffects, available)) break;
            result = candidate;
        }
        return result;
    }

    const GemLevelData* SkillEffectDefinition::GetCalculationRow(std::uint8_t level) const
    {
        if (level <= kMaxGemLevel) return GetLevel(level);
        const auto it = levels.find(level);
        return it == levels.end() || level > 40 ? nullptr : &it->second;
    }

    double SkillEffectDefinition::QualityStat(const std::string& key, std::uint8_t quality) const
    {
        const auto find = [&](const std::vector<QualityStatLine>& lines) -> std::optional<double> {
            const auto it = std::ranges::find(lines, key, &QualityStatLine::key);
            return it == lines.end() ? std::nullopt : std::optional(it->At(quality));
        };
        if (const auto value = find(qualityStats)) return *value;
        for (const auto& effect : additionalEffects) {
            if (const auto value = find(effect.qualityStats)) return *value;
        }
        return 0.0;
    }

    const GemLevelData* SkillEffectDefinition::GetTriggeredLevel(std::uint8_t lv) const
    {
        const auto clamped = std::clamp<std::uint8_t>(lv, 1, static_cast<std::uint8_t>(kMaxGemLevel));
        return LookupLevelWithFallback(triggeredLevels, clamped);
    }

    const SkillStatSetDefinition* SkillEffectDefinition::FindStatSet(std::uint32_t index) const
    {
        for (const auto& ss : statSets) {
            if (ss.index == index) {
                return &ss;
            }
        }
        return nullptr;
    }

    const AdditionalSkillEffectDefinition* SkillEffectDefinition::FindAdditionalEffect(
        std::string_view grantedEffectId) const
    {
        for (const auto& eff : additionalEffects) {
            if (eff.grantedEffectId == grantedEffectId) {
                return &eff;
            }
        }
        return nullptr;
    }

    bool DoesTypeExpressionMatch(
        const std::vector<std::string>& checkTypes,
        const std::unordered_set<std::string>& skillTypes)
    {
        if (checkTypes.empty()) {
            return true;
        }
        std::vector<bool> stack;
        stack.reserve(checkTypes.size());
        for (const auto& token : checkTypes) {
            if (token == "OR") {
                if (stack.size() >= 2) {
                    const bool rhs = stack.back();
                    stack.pop_back();
                    stack.back() = stack.back() || rhs;
                }
            } else if (token == "AND") {
                if (stack.size() >= 2) {
                    const bool rhs = stack.back();
                    stack.pop_back();
                    stack.back() = stack.back() && rhs;
                }
            } else if (token == "NOT") {
                if (!stack.empty()) {
                    stack.back() = !stack.back();
                }
            } else {
                stack.push_back(skillTypes.contains(token));
            }
        }
        for (const bool val : stack) {
            if (val) {
                return true;
            }
        }
        return false;
    }

    bool DataPack::LoadFromFile(const std::filesystem::path& path, std::string* errorOut)
    {
        std::ifstream ifs(path, std::ios::binary);
        if (!ifs) {
            if (errorOut) {
                *errorOut = "Could not open data pack file: " + path.string();
            }
            return false;
        }
        std::ostringstream oss;
        oss << ifs.rdbuf();
        return LoadFromJsonString(oss.str(), errorOut);
    }

    bool DataPack::LoadFromJsonString(std::string_view jsonText, std::string* errorOut)
    {
        bool gen1 = false;
        try {
            const auto root = nlohmann::json::parse(jsonText.begin(), jsonText.end());
            const auto meta = root.find("meta");
            if (meta != root.end()) {
                const auto generation = meta->find("contentGeneration");
                if (generation != meta->end()) {
                    if (!generation->is_number_integer() || generation->get<std::int64_t>() < 0 ||
                        generation->get<std::int64_t>() > 1) {
                        throw std::runtime_error("core 팩의 meta.contentGeneration이 지원하는 정수 세대(0, 1)가 아닙니다.");
                    }
                    gen1 = generation->get<std::int64_t>() == 1;
                }
            }
            const auto& c = root.at("constants");
            const auto& t = root.at("tables");
            PoEConstants nextConst;
            if (gen1) {
                const auto& schemaVersion = meta->at("schemaVersion");
                if (meta->at("schema") != "skyrimpoe.core" || !schemaVersion.is_number_integer() ||
                    schemaVersion != 2 || meta->at("game") != "poe2") {
                    throw std::runtime_error("meta의 schema, schemaVersion 또는 game 값이 세대 1 core와 일치하지 않습니다.");
                }
                if (root.size() != 5) {
                    throw std::runtime_error("최상위 키는 meta, constants, tables, classes, gems여야 합니다.");
                }
                if (!c.is_object() || c.size() != 1 || !c.contains("monsterDamageMult")) {
                    throw std::runtime_error("constants에는 monsterDamageMult만 있어야 합니다.");
                }
                const auto& multiplier = c.at("monsterDamageMult");
                if (!multiplier.is_number() || !std::isfinite(multiplier.get<double>()) || multiplier <= 0) {
                    throw std::runtime_error("monsterDamageMult는 유한한 양수여야 합니다.");
                }
                nextConst.monsterDamageMult = multiplier.get<double>();
                if (!t.is_object() || t.size() != 1 || !t.contains("expectedDefense")) {
                    throw std::runtime_error("tables에는 expectedDefense만 있어야 합니다.");
                }
                const auto& classes = root.at("classes");
                if (!classes.is_array() || !classes.empty()) {
                    throw std::runtime_error("classes는 빈 배열이어야 합니다.");
                }
            } else {
                nextConst.monsterDamageMult = c.value("monsterDamageMult", nextConst.monsterDamageMult);
            }

            const auto& defenseTable = t.at("expectedDefense");
            if (!defenseTable.is_array() || defenseTable.size() != 100) {
                if (errorOut) *errorOut = "expectedDefense는 정확히 100행인 배열이어야 합니다.";
                return false;
            }
            std::vector<ExpectedDefenseRow> nextDef;
            nextDef.reserve(defenseTable.size());
            for (std::uint32_t level = 1; level <= defenseTable.size(); ++level) {
                const auto& row = defenseTable.at(level - 1);
                const auto& rowLevel = row.at("level");
                if (!rowLevel.is_number_integer() || rowLevel != level) {
                    if (errorOut) {
                        *errorOut = "expectedDefense의 " + std::to_string(level)
                            + "번째 행에서 level은 행 번호와 같은 정수여야 합니다.";
                    }
                    return false;
                }
                ExpectedDefenseRow r;
                r.level = level;
                r.bestArmour = row.at("bestArmour").get<double>();
                r.bestEvasion = row.at("bestEvasion").get<double>();
                r.bestEnergyShield = row.at("bestEnergyShield").get<double>();
                r.bestResistTier = row.at("bestResistTier").get<double>();
                for (double value : { r.bestArmour, r.bestEvasion, r.bestEnergyShield, r.bestResistTier }) {
                    if (!std::isfinite(value) || value < 0.0) {
                        if (errorOut) {
                            *errorOut = "expectedDefense의 " + std::to_string(level)
                                + "번째 행에서 방어값은 0 이상의 유한한 수여야 합니다.";
                        }
                        return false;
                    }
                }
                nextDef.push_back(r);
            }

            if (gen1) {
                const auto version = meta->value("gameVersion", std::string{});
                auto nextGems = ParseGen1Gems(root.at("gems"), version == "1.0-preview" || version == "1.0-dev");
                constants_ = nextConst;
                expectedDefense_ = std::move(nextDef);
                classes_.clear();
                gems_.clear();
                gen1Gems_ = std::move(nextGems);
                qualityGems_ = std::make_shared<QualityGems>();
                generation_ = 1;
                loaded_ = true;
                return true;
            }

            std::unordered_map<std::string, ClassBase> nextClasses;
            for (const auto& cls : root.at("classes")) {
                ClassBase cb;
                cb.name = cls.at("name").get<std::string>();
                cb.baseStr = cls.at("baseStr").get<std::uint32_t>();
                cb.baseDex = cls.at("baseDex").get<std::uint32_t>();
                cb.baseInt = cls.at("baseInt").get<std::uint32_t>();
                nextClasses[cb.name] = std::move(cb);
            }

            std::unordered_map<std::string, SkillEffectDefinition> nextGems;
            for (const auto& [gid, g] : root.at("gems").items()) {
                SkillEffectDefinition def;
                def.id = g.value("id", gid);
                def.name = g.value("name", gid);
                def.color = static_cast<std::uint8_t>(g.value("color", 0));
                def.isSupport = g.value("support", false);
                def.kind = ParseGemKind(g.value("kind", ""));
                def.castTime = g.value("castTime", 0.0);
                def.spiritCost = g.value("spiritCost", 0u);
                if (g.contains("skillTypes")) {
                    for (const auto& st : g["skillTypes"]) def.skillTypes.insert(st.get<std::string>());
                }
                if (g.contains("requireSkillTypes")) {
                    def.requireSkillTypes = g["requireSkillTypes"].get<std::vector<std::string>>();
                }
                if (g.contains("excludeSkillTypes")) {
                    def.excludeSkillTypes = g["excludeSkillTypes"].get<std::vector<std::string>>();
                }
                if (g.contains("addSkillTypes")) {
                    def.addSkillTypes = g["addSkillTypes"].get<std::vector<std::string>>();
                }
                if (g.contains("weaponTypes")) {
                    for (const auto& wt : g["weaponTypes"]) def.weaponTypes.insert(wt.get<std::string>());
                }
                if (g.contains("constantStats") && g["constantStats"].is_object()) {
                    for (const auto& [sk, sv] : g["constantStats"].items()) {
                        if (sv.is_number()) def.constantStats[sk] = sv.get<double>();
                    }
                }
                if (g.contains("levels") && g["levels"].is_object()) {
                    for (const auto& [lk, lv] : g["levels"].items()) {
                        auto ld = ParseLevelData(lv);
                        def.levels[ld.level] = std::move(ld);
                    }
                }
                if (g.contains("triggeredEffect") && g["triggeredEffect"].is_object()) {
                    const auto& te = g["triggeredEffect"];
                    if (te.contains("requireSkillTypes")) {
                        def.triggeredRequireSkillTypes = te["requireSkillTypes"].get<std::vector<std::string>>();
                    }
                    if (te.contains("excludeSkillTypes")) {
                        def.triggeredExcludeSkillTypes = te["excludeSkillTypes"].get<std::vector<std::string>>();
                    }
                    if (te.contains("addSkillTypes")) {
                        def.triggeredAddSkillTypes = te["addSkillTypes"].get<std::vector<std::string>>();
                    }
                    if (te.contains("levels") && te["levels"].is_object()) {
                        for (const auto& [lk, lv] : te["levels"].items()) {
                            auto ld = ParseLevelData(lv);
                            def.triggeredLevels[ld.level] = std::move(ld);
                        }
                    }
                }
                nextGems[def.id] = std::move(def);
            }

            constants_ = nextConst;
            expectedDefense_ = std::move(nextDef);
            classes_ = std::move(nextClasses);
            gems_ = std::move(nextGems);
            generation_ = 0;
            loaded_ = true;
            return true;
        } catch (const std::exception& e) {
            if (errorOut) {
                *errorOut = gen1 ? std::string("세대 1 core 적재 실패. ") + e.what() : e.what();
            }
            return false;
        }
    }

    double DataPack::MonsterLife(std::uint32_t level) const noexcept
    {
        const auto& tables = ActiveRuleValues().levelTables;
        return tables.At(tables.life, level);
    }

    double DataPack::MonsterDamage(std::uint32_t level) const noexcept
    {
        const auto& tables = ActiveRuleValues().levelTables;
        return tables.At(tables.damage, level);
    }

    double DataPack::MonsterAccuracy(std::uint32_t level) const noexcept
    {
        const auto& tables = ActiveRuleValues().levelTables;
        return tables.At(tables.accuracy, level);
    }

    double DataPack::MapLevelLifeMult(std::uint32_t level) const noexcept
    {
        const auto& tables = ActiveRuleValues().levelTables;
        return tables.At(tables.mapLevelLifeMult, level);
    }

    const ExpectedDefenseRow& DataPack::ExpectedDefense(std::uint32_t level) const noexcept
    {
        static const ExpectedDefenseRow kFallback{};
        if (expectedDefense_.empty()) return kFallback;
        return expectedDefense_[ClampLevelIndex(level, expectedDefense_.size())];
    }

    const ClassBase* DataPack::FindClass(const std::string& name) const
    {
        const auto it = classes_.find(name);
        return it == classes_.end() ? nullptr : &it->second;
    }

    const SkillEffectDefinition* DataPack::FindGem(
        const std::string& gemId, std::uint32_t generation, std::uint8_t quality) const
    {
        if (generation > 1) return nullptr;
        const auto& catalog = generation == 0 ? gems_ : gen1Gems_;
        const auto it = catalog.find(gemId);
        if (it == catalog.end()) return nullptr;
        const auto& base = it->second;
        if (generation != 1 || quality == 0 || !qualityGems_ || (base.qualityStats.empty() &&
            std::ranges::all_of(base.additionalEffects, [](const auto& effect) { return effect.qualityStats.empty(); }))) {
            return &base;
        }
        std::scoped_lock lock(qualityGems_->mutex);
        const auto [found, inserted] = qualityGems_->byGem[gemId].try_emplace(quality, base);
        if (inserted) {
            auto& gem = found->second;
            AddQuality(gem, quality);
            gem.constantStats = gem.statSets.front().constantStats;
            for (auto& effect : gem.additionalEffects) AddQuality(effect, quality);
        }
        return &found->second;
    }

    bool DataPack::CanSupportApply(
        const std::string& supportGemId,
        const std::string& activeGemId,
        const std::unordered_set<std::string>* extraSkillTypes, std::uint32_t generation) const
    {
        const auto* sup = FindGem(supportGemId, generation);
        const auto* act = FindGem(activeGemId, generation);
        if (!sup || !act || !sup->isSupport || sup->kind == GemKind::Trigger || act->isSupport) {
            return false;
        }
        if (generation == 1) {
            // Ground impacts place a cloud or oil instead of launching a second
            // projectile from an actor. A mirage cannot time a perfect Snipe.
            if ((activeGemId == "gem.GasArrow" || activeGemId == "gem.OilGrenade") &&
                (supportGemId == "sup.Fork" || supportGemId == "sup.Pierce1" ||
                 supportGemId == "sup.Pierce2" || supportGemId == "sup.Chain1")) return false;
            if (activeGemId == "gem.Snipe" && extraSkillTypes && extraSkillTypes->contains("UsedByClone") &&
                (supportGemId == "sup.MagnifiedArea1" || supportGemId == "sup.MagnifiedArea2" ||
                 supportGemId == "sup.ConcentratedArea")) return false;
            // In this pack Poison Burst already applies one guaranteed poison on
            // the explosion. Suppressing the arrow's passive poison would be a loss.
            if (activeGemId == "gem.PoisonBurstArrow" && supportGemId == "sup.Poison1" &&
                FindGem("gem.ProjectedMirage", 1)) return false;
            // These buffs use the power button. There is no hand-cast interval.
            if (act->kind == GemKind::Power && act->skillTypes.contains("Spell") &&
                (supportGemId == "sup.RapidCasting1" || supportGemId == "sup.RapidCasting2") &&
                FindGem("gem.ProjectedMirage", 1)) return false;
            // The disc has a fixed hit interval. Its trigger has no attack animation to accelerate.
            if (activeGemId == "gem.Sandblast" && supportGemId == "sup.RapidAttacks2") return false;
            // The 0.5 rows retained by the development pack omit Hit for
            // these confirmed attacks. Do not assume that every Attack hits.
            if (RequiresAttackHit(supportGemId) && (activeGemId == "gem.Cyclone" || activeGemId == "gem.LightningArrow" ||
                    activeGemId == "gem.IceShot" || activeGemId == "gem.PoisonBurstArrow" ||
                    activeGemId == "gem.StormcallerArrow" || activeGemId == "gem.HeraldOfIce" ||
                    activeGemId == "gem.HeraldOfThunder")) {
                auto types = act->skillTypes;
                types.insert("Hit");
                return CanSupportApplyToTypes(supportGemId, types, extraSkillTypes, generation);
            }
            // The curse is active only while the target is inside the aura. It
            // spends no per-cast mana and has neither cast time nor expiry timer.
            if ((activeGemId == "gem.Despair" || activeGemId == "gem.ElementalWeakness") &&
                extraSkillTypes && extraSkillTypes->contains("AuraAffectsEnemies") &&
                (supportGemId == "sup.Efficiency2" || supportGemId == "sup.ProlongedDuration2" ||
                 supportGemId == "sup.RapidCasting1" || supportGemId == "sup.RapidCasting2")) return false;
            // The permanent swarm has a spawn interval but no base skill duration.
            if (activeGemId == "gem.RavenousSwarm" && supportGemId == "sup.ProlongedDuration2") return false;
            // The projection's timers are independent of the socketed projectile.
            if (activeGemId == "gem.ProjectedMirage" &&
                (supportGemId == "sup.ProlongedDuration2" || supportGemId == "sup.CooldownRecovery2")) {
                const auto* spawn = act->FindAdditionalEffect("MirageArcherSpawnPlayer");
                return spawn && CanSupportApplyToTypes(supportGemId, spawn->skillTypes, extraSkillTypes, generation);
            }
            // These supports modify a secondary effect. Do not merge types from
            // the reservation, cry or release into a single synthetic attack.
            if ((activeGemId == "gem.BladeOfNight" &&
                    (supportGemId == "sup.AbundantRemnants2" || supportGemId == "sup.HarmonicRemnants2")) ||
                (activeGemId == "gem.WindDancer" && (RequiresAttackHit(supportGemId) ||
                    supportGemId == "sup.MagnifiedArea2" || supportGemId == "sup.CooldownRecovery2")) ||
                (activeGemId == "gem.IronWard" && supportGemId == "sup.MagnifiedArea2") ||
                ((activeGemId == "gem.InfernalCry" || activeGemId == "gem.Intimidate" ||
                    activeGemId == "gem.AncestralCry" || activeGemId == "gem.ShockAndAwe" ||
                    activeGemId == "gem.SlicingWinds") && RequiresAttackHit(supportGemId))) {
                return std::ranges::any_of(act->additionalEffects, [&](const auto& effect) {
                    return CanSupportApplyToTypes(supportGemId, effect.skillTypes, extraSkillTypes, generation);
                });
            }
        }
        return CanSupportApplyToTypes(supportGemId, act->skillTypes, extraSkillTypes, generation);
    }

    bool DataPack::CanSupportApplyToTypes(
        const std::string& supportGemId,
        const std::unordered_set<std::string>& targetSkillTypes,
        const std::unordered_set<std::string>* extraSkillTypes, std::uint32_t generation) const
    {
        const auto* sup = FindGem(supportGemId, generation);
        if (!sup || !sup->isSupport || sup->kind == GemKind::Trigger) {
            return false;
        }
        auto types = targetSkillTypes;
        // Native strike bindings still use the pre-1.0 type name. Limit the alias
        // to the support that needs it to avoid changing existing socket rules.
        if (generation == 1 && supportGemId == "sup.AncestralCall2" && types.contains("Attack") &&
            types.contains("Melee") && types.contains("MeleeSingleTarget")) types.insert("Strike");
        if (extraSkillTypes) {
            types.insert(extraSkillTypes->begin(), extraSkillTypes->end());
        }
        if (!sup->requireSkillTypes.empty() && !DoesTypeExpressionMatch(sup->requireSkillTypes, types)) {
            return false;
        }
        if (!sup->excludeSkillTypes.empty() && DoesTypeExpressionMatch(sup->excludeSkillTypes, types)) {
            return false;
        }
        return true;
    }

    bool DataPack::CanTriggerLinkAttack(
        const std::string& triggerGemId,
        const std::string& attackGemId, std::uint32_t generation) const
    {
        const auto* trig = FindGem(triggerGemId, generation);
        const auto* atk = FindGem(attackGemId, generation);
        if (!trig || !atk || trig->kind != GemKind::Trigger || atk->isSupport ||
            (generation == 1 && GemForms::HoldsSkillGem(triggerGemId))) {
            return false;
        }
        if (!trig->requireSkillTypes.empty() && !DoesTypeExpressionMatch(trig->requireSkillTypes, atk->skillTypes)) {
            return false;
        }
        if (!trig->excludeSkillTypes.empty() && DoesTypeExpressionMatch(trig->excludeSkillTypes, atk->skillTypes)) {
            return false;
        }
        return true;
    }

    bool DataPack::CanTriggerSocketSpell(
        const std::string& triggerGemId,
        const std::string& spellGemId, std::uint32_t generation) const
    {
        const auto* trig = FindGem(triggerGemId, generation);
        const auto* spell = FindGem(spellGemId, generation);
        if (generation == 1 && GemForms::HoldsSkillGem(triggerGemId)) {
            if (!trig || !spell || !GemForms::AllowedMetaSkill(triggerGemId, spellGemId)) return false;
            if (triggerGemId == "gem.Pounce") return trig->kind == GemKind::Power && spell->skillTypes.contains("Mark");
            if (trig->kind != GemKind::Trigger) return false;
            if (triggerGemId == "gem.Blasphemy")
                return spell->skillTypes.contains("AppliesCurse") || spell->skillTypes.contains("Curse");
            const auto usable = [](const auto& effect) { return effect.skillTypes.contains("MirageArcherCanUse"); };
            return usable(*spell) || std::ranges::any_of(spell->additionalEffects, usable);
        }
        if (!trig || !spell || trig->kind != GemKind::Trigger || spell->kind != GemKind::Spell) {
            return false;
        }
        if (trig->triggeredRequireSkillTypes && !trig->triggeredRequireSkillTypes->empty()) {
            if (!DoesTypeExpressionMatch(*trig->triggeredRequireSkillTypes, spell->skillTypes)) {
                return false;
            }
        }
        if (trig->triggeredExcludeSkillTypes && !trig->triggeredExcludeSkillTypes->empty()) {
            if (DoesTypeExpressionMatch(*trig->triggeredExcludeSkillTypes, spell->skillTypes)) {
                return false;
            }
        }
        return true;
    }
}
