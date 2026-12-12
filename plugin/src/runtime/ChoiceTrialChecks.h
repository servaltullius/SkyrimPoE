#pragma once

#include "core/AilmentSystem.h"
#include "core/ChayulaFlames.h"
#include "core/PassiveTree.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <string_view>

// Only for the 1.0 comparison fixture. Run the same checks on the real panel's committed
// snapshot and during --check-choice-tree, including intermediate states after a refund.
namespace SkyrimPoE::Runtime::ChoiceTrial
{
    [[nodiscard]] inline std::string_view CheckEffects(const Core::PassiveTreeData& data,
        const Core::PassiveTreeState& tree, const Core::StatSnapshot& stats)
    {
        using namespace Core;
        const auto choice = [&](std::uint32_t id) -> std::uint32_t {
            const auto it = tree.choiceSelections.find(id);
            return it == tree.choiceSelections.end() ? 0 : it->second;
        };
        const auto& p = stats.passiveAilments;
        if (!p.choiceRules || !stats.poe2Passives || stats.gemGeneration != 1) return "시험 트리";
        const auto gem = choice(60287);
        if (stats.requiredAttributeSkillLevels != std::array<int, 3>{
                gem == 32952 ? 2 : 0, gem == 63259 ? 2 : 0, gem == 37397 ? 2 : 0 }) return "마석 이식";
        const auto style = choice(57008);
        if (p.HasRestraint() != (style == 60964) || p.HasAbundance() != (style == 14514) ||
            p.HasFeint() != (style == 25284)) return "방어 방식";

        const auto chaos = choice(3781);
        Unravelling cycle;
        for (int i = 0; i < 3; ++i) {
            const auto element = cycle.Advance(p.unravelling, i == 0 ? 0.0 : 2.0, [](unsigned) { return 0u; });
            HitAilmentInput hit;
            hit.SetChaosAilments(p, false, element);
            if (p.unravelling != (chaos == 42427) || hit.igniteDealsChaos ||
                hit.chaosContributesToIgnite != (chaos == 63530 || (chaos == 42427 && i == 0)) ||
                hit.chaosContributesToFreeze != (chaos == 48096 || (chaos == 42427 && i == 1)) ||
                hit.chaosContributesToShock != (chaos == 53592 || (chaos == 42427 && i == 2)))
                return "혼돈의 실낱";
        }

        const auto projectile = choice(42416);
        const auto factor = [&](double metres) {
            return ProjectileHitFactor(p.Proximity(), metres * 10 * kPoe2ToSkyrimDistanceScale);
        };
        if (std::abs(factor(3.5) - (projectile == 41875 ? 1.2 : 1.0)) > 1e-6 ||
            std::abs(factor(5.25) - (projectile ? 1.1 : 1.0)) > 1e-6 ||
            std::abs(factor(7) - (projectile == 59542 ? 1.2 : 1.0)) > 1e-6)
            return "투사체 이동 거리";

        const auto crusade = choice(52121);
        if (p.periodicGlory != (crusade ? 3 : 0)) return "영광 수급";
        for (const auto condition : { PassiveCondition::SingleRareNearby, PassiveCondition::Surrounded }) {
            bool damage = false, protection = false;
            if (p.conditional) {
                for (const auto& [predicate, bonus] : p.conditional->groups) {
                    if (predicate.kind != condition) continue;
                    damage |= bonus.crusadeDamage;
                    protection |= bonus.crusadeProtection;
                }
            }
            const bool rare = condition == PassiveCondition::SingleRareNearby;
            if (damage != (crusade == (rare ? 48839u : 996u)) || protection != (crusade == (rare ? 996u : 48839u)))
                return "십자군 이끌기";
        }
        const auto colour = choice(52395);
        if (p.redFlamesOnly != (colour == 56331) || p.blueFlamesOnly != (colour == 26283) ||
            p.purpleFlamesOnly != (colour == 664) || p.remnantRangeIncPct != (colour ? 50 : 0) ||
            p.remnantEffectIncPct != (colour ? 50 : 0) ||
            ChayulaRules::FromSnapshot(stats).has_value() != tree.IsAllocated(50098)) return "자각몽";

        const auto path = choice(16433);
        if (PassiveTree::ComputeGrantedPassivePoints(data, tree) != (tree.IsAllocated(12183) ? 1 : 0) + (path ? 4 : 0))
            return "일반 포인트";
        if (path) {
            const auto* cls = data.FindClassByContentId(path == 12795 ? "cls.Sorceress" : "cls.Warrior");
            const auto* node = data.FindNode(16433);
            const auto* selected = node ? PassiveTree::SelectedEffect(*node, tree) : nullptr;
            if (!cls || !selected || selected->grantsClassStart != cls->id) return "추가 시작점";
        }

        // This trial does not toggle persistent skills during its sweep.
        std::size_t sources = 0;
        for (const auto id : tree.allocatedNodes) {
            const auto* node = data.FindNode(id);
            if (!node) return "노드 누락";
            const auto* effect = node->directGrant ? &*node->directGrant : PassiveTree::SelectedEffect(*node, tree);
            if (!effect || !effect->grantSkill) continue;
            const auto* plan = FindGrantedSkill(stats.grantedSkills, effect->grantSkill->id);
            const GrantedSkillSource source{ id, effect->effectId };
            if (!plan || plan->level != 20 || plan->Ready() == effect->deferred ||
                plan->reason != effect->deferredReason || plan->enabled != (plan->Ready() && plan->activation == "builtIn") ||
                std::ranges::find(plan->sources, source) == plan->sources.end()) return "부여 스킬";
            ++sources;
        }
        std::size_t found = 0;
        for (const auto& plan : stats.grantedSkills) found += plan.sources.size();
        return sources == found ? "" : "잔여 부여 출처";
    }
}
