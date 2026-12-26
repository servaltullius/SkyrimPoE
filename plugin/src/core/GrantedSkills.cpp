#include "core/GrantedSkills.h"

#include "core/PassiveTree.h"
#include "core/SandDisk.h"
#include "core/BladePillar.h"
#include "core/StatEngine.h"
#include "core/BloodLoss.h"
#include "core/RunicWard.h"
#include "core/ChayulaFlames.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace SkyrimPoE::Core
{
    GrantedAttackRoll RollGrantedAttack(double multiplier, const StatSnapshot& stats,
        double damageRoll01, double criticalRoll01) noexcept
    {
        GrantedAttackRoll result;
        if (!std::isfinite(multiplier) || multiplier <= 0.0 || !std::isfinite(damageRoll01) || !std::isfinite(criticalRoll01)) return result;
        result.critical = !stats.resoluteTechnique && (stats.grantedAttackCritChancePct >= 100.0 ||
            std::clamp(criticalRoll01, 0.0, 1.0) * 100.0 < stats.grantedAttackCritChancePct);
        // The hit interval is fixed. Attack speed is not a second damage multiplier here.
        const double factor = multiplier * stats.AttackDamageFactor() *
            (result.critical ? stats.grantedAttackCritMultiplier : 1.0);
        for (std::size_t i = 0; i < result.base.byType.size(); ++i) {
            const auto& range = stats.grantedAttackBase.byType[i];
            const double hit = std::lerp(range.min, range.max, std::clamp(damageRoll01, 0.0, 1.0)) * factor;
            if (std::isfinite(hit) && hit > 0.0) result.base.byType[i] = { hit, hit };
        }
        return result;
    }

    namespace
    {
        using json = nlohmann::json;

        void Require(bool ok, const std::string& key)
        {
            if (!ok) throw std::runtime_error("Invalid granted skill data: " + key);
        }

        std::uint32_t ReadValue(const json& value)
        {
            Require(value.is_number_unsigned() && value.get<std::uint64_t>() <=
                std::numeric_limits<std::uint32_t>::max(), "unsigned integer");
            return value.get<std::uint32_t>();
        }

        int ReadSigned(const json& value)
        {
            Require(value.is_number_integer() && value.get<double>() >= std::numeric_limits<int>::min() &&
                value.get<double>() <= std::numeric_limits<int>::max(), "signed integer");
            return value.get<int>();
        }

        GrantedStatSet ReadSet(const json& sets, const std::string& id, std::size_t index)
        {
            const auto& set = sets.at(id);
            const auto& levels = set.at("levels");
            Require(levels.is_array() && levels.size() == 40, id);
            const auto& row = levels.at(index);
            Require(ReadValue(row.at("level")) == index + 1, id);
            GrantedStatSet out;
            out.id = id;
            out.baseMultiplier = ReadSigned(row.at("baseMultiplier"));
            out.spellCritChance = ReadSigned(row.at("spellCritChance"));
            out.attackCritChance = ReadSigned(row.at("attackCritChance"));
            const auto add = [&](const std::string& key, double value) {
                Require(!key.empty() && std::isfinite(value) && out.stats.emplace(key, value).second, key);
            };
            const auto read = [&](const json& values) {
                Require(values.is_object(), id);
                for (const auto& [key, value] : values.items()) {
                    Require(value.is_number(), key);
                    add(key, value.get<double>());
                }
            };
            read(set.at("constants"));
            read(row.at("additionalStats"));
            for (const auto& key : set.at("implicit").get<std::vector<std::string>>()) add(key, 1);
            // GGPK의 floatStats는 보간 계수다. 실제 레벨의 피해와 소모는 해석된 값에서 읽는다.
            const auto ids = row.at("floatStatIds").get<std::vector<std::string>>();
            const auto& resolved = row.at("baseResolvedValues");
            Require(resolved.is_array() && ids.size() == resolved.size() && row.at("floatStats").size() == ids.size(), id);
            for (std::size_t i = 0; i < ids.size(); ++i) {
                Require(row.at("floatStats").at(ids[i]).is_number() && resolved.at(i).is_number(), id);
                add(ids[i], resolved.at(i).get<double>());
            }
            return out;
        }

        GrantedSubEffect ReadEffect(const json& data, const std::string& id, std::size_t index,
            std::set<std::string>& usedSets)
        {
            const auto& effect = data.at("effects").at(id);
            const auto& levels = effect.at("levels");
            Require(levels.is_array() && levels.size() == 40, id);
            const auto& row = levels.at(index);
            Require(ReadValue(row.at("level")) == index + 1 && row.at("costMultiplier") == 100 &&
                row.at("reservationMultiplier") == 100, id);
            GrantedSubEffect out;
            out.id = id;
            out.isSupport = effect.at("isSupport").get<bool>();
            out.cooldownMs = ReadValue(row.at("cooldown"));
            out.storedUses = ReadValue(row.at("storedUses"));
            const auto types = effect.at("costTypes").get<std::vector<std::string>>();
            const auto& amounts = row.at("costAmounts");
            Require(amounts.is_array() && types.size() == amounts.size(), id);
            std::set<std::string> unique;
            for (std::size_t i = 0; i < types.size(); ++i) {
                const auto& key = types[i];
                Require(unique.insert(key).second, key);
                auto resource = key;
                const bool drain = resource.ends_with("PerMinute");
                if (drain) resource.resize(resource.size() - 9);
                const bool percent = resource.ends_with("Percent");
                if (percent) resource.resize(resource.size() - 7);
                const auto divisor = ReadValue(data.at("costDivisors").at(key));
                Require(divisor == (drain ? 60u : 1u) && (resource == "Mana" || resource == "Life" ||
                    resource == "ES" || resource == "Ward"), key);
                const auto cost = ReadValue(amounts.at(i));
                if (cost) out.costs.push_back({ resource, static_cast<double>(cost) / divisor, drain, percent });
            }
            for (const auto& name : effect.at("statSets").get<std::vector<std::string>>()) {
                Require(unique.insert(name).second, name);
                usedSets.insert(name);
                out.statSets.push_back(ReadSet(data.at("statSets"), name, index));
            }
            Require(!out.statSets.empty(), id);
            return out;
        }
    }

    double GrantedStatSet::Stat(std::string_view key, double fallback) const noexcept
    {
        const auto it = stats.find(key);
        return it == stats.end() ? fallback : it->second;
    }

    bool GrantedStatSet::Has(std::string_view key) const noexcept
    {
        return stats.contains(key);
    }

    std::uint8_t GrantedSkillCatalog::NaturalLevel(std::uint32_t exileLevel) const noexcept
    {
        return static_cast<std::uint8_t>(std::upper_bound(requirements.begin(), requirements.end(), exileLevel) -
            requirements.begin());
    }

    GrantedSkillCatalog ReadGrantedSkills(const json& source,
        const std::unordered_map<std::uint32_t, PassiveNodeDef>& nodes)
    {
        GrantedSkillCatalog catalog;
        const auto table = source.find("choiceSkillData");
        std::set<std::string> usedEffects, usedSets;
        std::array<std::uint8_t, 20> sockets{};
        if (table != source.end()) {
            const auto& data = *table;
            const auto& levels = data.at("levelRequirements");
            const auto& counts = data.at("socketCounts");
            Require(levels.is_array() && levels.size() == 20 && counts.is_array() && counts.size() == 20 &&
                data.at("effects").is_object() && data.at("statSets").is_object(), "progression");
            for (std::size_t i = 0; i < 20; ++i) {
                const auto threshold = ReadValue(levels.at(i));
                const auto count = ReadValue(counts.at(i));
                Require((i == 0 ? threshold == 0 : threshold > catalog.requirements[i - 1]) &&
                    threshold <= 100 && count >= 2 && count <= 5 && (!i || count >= sockets[i - 1]), "level");
                catalog.requirements[i] = threshold;
                sockets[i] = static_cast<std::uint8_t>(count);
            }
        }
        for (const auto& [parent, node] : nodes) {
            const auto options = node.directGrant ? std::span(&*node.directGrant, 1) : std::span(node.choiceEffects);
            for (const auto& option : options) {
                if (!option.grantSkill) continue;
                const auto& g = *option.grantSkill;
                Require(table != source.end(), g.id);
                const auto& data = *table;
                const auto& effect = data.at("effects").at(g.id);
                Require(effect.at("active") == g.active && effect.at("statSets") == g.statSets &&
                    effect.at("isSupport") == false, g.id);
                auto [ent, fresh] = catalog.skills.try_emplace(g.id);
                if (!fresh) {
                    const auto& first = ent->second.front();
                    Require(first.name == g.nameKo && first.activation == g.activation &&
                        first.weaponRequirement == g.weaponRequirement && first.description == g.descriptionKo &&
                        std::ranges::equal(first.additional, g.additional, {}, &GrantedSubEffect::id), g.id);
                    continue;
                }
                std::set<std::string> linked{ g.id };
                for (const auto& extra : g.additional) Require(linked.insert(extra).second, extra);
                usedEffects.insert(linked.begin(), linked.end());
                // 원본 표 40행을 전부 검증하되 부여 스킬은 요구 능력치가 없어 자연 레벨 20까지만 쓴다.
                for (std::size_t i = 0; i < 40; ++i) {
                    auto main = ReadEffect(data, g.id, i, usedSets);
                    GrantedSkillPlan plan;
                    plan.id = g.id;
                    plan.name = g.nameKo;
                    plan.description = g.descriptionKo;
                    plan.activation = g.activation;
                    plan.weaponRequirement = g.weaponRequirement;
                    plan.level = static_cast<std::uint8_t>(i + 1);
                    plan.castTimeMs = ReadValue(effect.at("castTime"));
                    plan.cooldownMs = main.cooldownMs;
                    plan.storedUses = main.storedUses;
                    plan.reservation = ReadValue(effect.at("levels").at(i).at("reservation"));
                    plan.costs = std::move(main.costs);
                    plan.statSets = std::move(main.statSets);
                    for (const auto& extra : g.additional) plan.additional.push_back(ReadEffect(data, extra, i, usedSets));
                    if (node.directGrant) {
                        plan.sources.push_back({ parent, parent });
                        Require(ChayulaRules::FromPlan(plan).has_value(), g.id);
                        plan.sources.clear();
                    }
                    if (parent == 15622) {
                        Require(plan.statSets.front().Has("skill_is_infilitrator_stolen_kalguuran_skill"), g.id);
                        plan.reservation = 0;
                        for (auto& cost : plan.costs) {
                            Require(cost.resource == "Ward" && !cost.percent && !cost.perSecond, g.id);
                            cost.amount = std::round(cost.amount / 2.0);
                        }
                    }
                    const auto charges = plan.statSets.front().Stat("flask_throw_base_charges_used");
                    if (parent == 57141) {
                        Require(charges == 5, g.id);
                        plan.costs.push_back({ "ManaFlask", charges });
                    }
                    if (parent == SandDisk::kSource.nodeId && option.effectId == SandDisk::kSource.effectId) {
                        plan.sources.push_back(SandDisk::kSource);
                        Require(SandDisk::FromPlan(plan, 1.0, 1.0).has_value(), g.id);
                        plan.sources.clear();
                    } else if (parent == BladePillarRules::kSource.nodeId &&
                        option.effectId == BladePillarRules::kSource.effectId) {
                        plan.sources.push_back(BladePillarRules::kSource);
                        Require(BladePillarRules::FromPlan(plan, 1.0, 1.0, 1.0).has_value(), g.id);
                        plan.sources.clear();
                    } else if (parent == BloodLossRules::kSource.nodeId &&
                        option.effectId == BloodLossRules::kSource.effectId) {
                        plan.sources.push_back(BloodLossRules::kSource);
                        Require(BloodLossRules::FromPlan(plan).has_value(), g.id);
                        plan.sources.clear();
                    } else if (const GrantedSkillSource rune{ parent, option.effectId };
                        rune == RunicWardRules::kLeylines || rune == RunicWardRules::kRemnants) {
                        Require(plan.reservation == 0 && ReadValue(effect.at("levels").at(i).at("reservation")) == 30, g.id);
                        plan.sources.push_back(rune);
                        Require(RunicWardRules::FromPlan(plan).has_value(), g.id);
                        plan.sources.clear();
                    }
                    if (i < sockets.size()) {
                        plan.sockets = sockets[i];
                        ent->second[i] = std::move(plan);
                    }
                }
            }
        }
        if (table != source.end()) {
            Require(usedEffects.size() == table->at("effects").size() &&
                usedSets.size() == table->at("statSets").size(), "unused effects or stat sets");
        }
        return catalog;
    }

    const GrantedSkillPlan* FindGrantedSkill(std::span<const GrantedSkillPlan> skills, std::string_view id) noexcept
    {
        const auto it = std::ranges::find(skills, id, &GrantedSkillPlan::id);
        return it == skills.end() ? nullptr : &*it;
    }

    bool SetGrantedSkillEnabled(const PassiveTreeData& data, PassiveTreeState& state,
        std::uint32_t exileLevel, GrantedSkillSource source, bool expected, bool enabled)
    {
        const auto skills = BuildGrantedSkills(data, state, exileLevel);
        for (const auto& skill : skills) {
            if (skill.activation != "persistent" || !skill.Ready() || skill.reservation != 0 ||
                !skill.costs.empty() || skill.sources.size() != 1 || skill.sources.front() != source) continue;
            if (skill.enabled != expected || enabled == expected) return false;
            if (enabled) return state.enabledGrantedSkills.emplace(source.nodeId, source.effectId).second;
            return state.enabledGrantedSkills.erase(source.nodeId) == 1;
        }
        return false;
    }

    std::vector<GrantedSkillPlan> BuildGrantedSkills(
        const PassiveTreeData& tree, const PassiveTreeState& state, std::uint32_t exileLevel)
    {
        std::vector<GrantedSkillPlan> result;
        if (!tree.UsesChoiceRules() || state.generation != 1 || !state.classSelected ||
            (state.choiceSelections.empty() && !state.IsAllocated(ChayulaRules::kSource.nodeId))) {
            return result;
        }
        const auto& catalog = tree.SkillCatalog();
        const auto level = catalog.NaturalLevel(exileLevel);
        for (const auto nodeId : state.allocatedNodes) {
            const auto* node = tree.FindNode(nodeId);
            if (!node || node->ascendancyId != state.ascendancyId) continue;
            const auto* option = node->directGrant ? &*node->directGrant : PassiveTree::SelectedEffect(*node, state);
            if (!option || !option->grantSkill) continue;
            const auto& id = option->grantSkill->id;
            const auto entry = catalog.skills.find(id);
            if (entry == catalog.skills.end() || level == 0) continue;
            auto it = std::ranges::find(result, id, &GrantedSkillPlan::id);
            if (it == result.end()) {
                result.push_back(entry->second[level - 1]);
                it = std::prev(result.end());
                const GrantedSkillSource source{ nodeId, option->effectId };
                const bool supported = (source == SandDisk::kSource && id == SandDisk::kSkill) ||
                    (source == BladePillarRules::kSource && id == BladePillarRules::kSkill) ||
                    (source == BloodLossRules::kSource && id == BloodLossRules::kSkill) ||
                    (source == RunicWardRules::kLeylines && id == RunicWardRules::kLeylineSkill) ||
                    (source == RunicWardRules::kRemnants && id == RunicWardRules::kRemnantSkill) ||
                    (source == ChayulaRules::kSource && id == ChayulaRules::kSkill);
                if (option->deferred || !supported) {
                    it->reason = option->deferredReason.empty() ?
                        "이 전직 스킬은 추후 적용됩니다." : option->deferredReason;
                }
            }
            const GrantedSkillSource source{ nodeId, option->effectId };
            if (std::ranges::find(it->sources, source) == it->sources.end()) it->sources.push_back(source);
            const auto enabled = state.enabledGrantedSkills.find(nodeId);
            it->enabled |= it->Ready() && (it->activation == "builtIn" || (it->activation == "persistent" &&
                enabled != state.enabledGrantedSkills.end() && enabled->second == source.effectId));
        }
        return result;
    }
}
