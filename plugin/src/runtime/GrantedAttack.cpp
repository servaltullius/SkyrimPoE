#include "PCH.h"
#include "runtime/GrantedAttack.h"

#include "core/BladePillar.h"
#include "core/DamageConversion.h"
#include "core/StatEngine.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/SkillExecution.h"

#include <random>

namespace SkyrimPoE::Runtime
{
    double DealGrantedAttack(GrantedHit kind, RE::Actor* target, const Core::StatSnapshot& snapshot,
        const Core::DataPack& pack, const Core::Config& config, std::uint64_t generation, double multiplier,
        Core::WarcryEmpowerment empowerment)
    {
        if (!target || generation != CombatHooks::CombatGeneration()) return 0;
        static thread_local std::mt19937_64 rng{ std::random_device{}() };
        std::uniform_real_distribution<double> roll(0.0, 1.0);
        auto attack = Core::RollGrantedAttack(multiplier, snapshot, roll(rng), roll(rng));
        if (kind == GrantedHit::BladeZap) Core::BladePillarRules::ConvertZap(attack.base);
        const auto* gale = kind == GrantedHit::GaleForce && snapshot.windDancer ? &*snapshot.windDancer : nullptr;
        if (kind == GrantedHit::GaleForce && (!gale || gale->key.slot >= snapshot.slotStats.size() ||
                snapshot.slotStats[gale->key.slot].gemInstanceId != gale->key.instance)) return 0;
        const auto* slot = gale ? &snapshot.slotStats[gale->key.slot] : nullptr;
        const bool noElemental = snapshot.dealNoElemental || (slot && slot->dealNoElemental);
        const bool noChaos = snapshot.passiveAilments.dealOnlyFire || (slot && slot->dealNoChaos);
        if (kind != GrantedHit::BladeEruption) empowerment.firePct = 0.0;
        const auto resolved = ResolveNativeHit(target, attack.base, snapshot, {
            .attack = true, .melee = kind == GrantedHit::BladeEruption,
            .area = kind != GrantedHit::BladeZap, .triggered = true,
            .supportDamage = slot ? slot->supportDamage : Core::SupportDamage{}, .warcry = empowerment
        }, false, snapshot.mainHandMace, noElemental, noChaos,
            attack.critical ? snapshot.grantedTargetCritical : Core::TargetCriticalBonus{});
        const auto& damage = resolved.hit;
        const auto poe = damage.TotalAverage();
        const double skyrim = Core::ConvertOffenseHit(poe, snapshot.exileLevel, pack, config);
        if (!(poe > 0.0) || !(skyrim > 0.0)) return 0;
        const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
        const auto type = static_cast<Core::DamageType>(strongest - damage.byType.begin());
        const auto life = PassiveRuntime::TargetLife(target);
        double dealt = 0.0;
        if (!SkillExecution::DealDirectSkillDamage(target, skyrim, type, false, false, false,
                Core::PhysicalDamageFraction(damage), &damage, nullptr, &snapshot, false, &dealt) ||
            generation != CombatHooks::CombatGeneration()) return 0;
        PassiveRuntime::RecordHit({ target, attack.critical, true, &snapshot, generation, resolved.openingLife });
        Core::SkillAilmentModifiers modifiers;
        modifiers.cannotStun = kind == GrantedHit::SandDisk;
        modifiers.rageMeleeHit = kind == GrantedHit::BladeEruption;
        modifiers.rageAxeHit = modifiers.rageMeleeHit && snapshot.mainHandAxe;
        if (modifiers.rageMeleeHit) PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, generation);
        modifiers.damageDealtPoe = dealt * (poe / skyrim);
        (void)AilmentRuntime::ApplyPlayerHitAilments(target, resolved.ailments, attack.critical,
            AilmentRuntime::HitKind::Attack, 0.0, false, 0.0, 0.0, 0.0, false, 0.0, modifiers,
            nullptr, false, life, generation);
        return dealt;
    }
}
