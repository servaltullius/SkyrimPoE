#include "core/WeaponPassives.h"
#include "core/PassiveStatParser.h"
#include "core/StatEngine.h"

#include <memory>

namespace SkyrimPoE::Core
{
    namespace
    {
        using W = WeaponPassives;
        using PC = PassiveCondition;
        constexpr PassivePredicate nearbyMelee{ PC::TargetDistance, 2.0, false, DistanceFilter::Within };
        struct Field { const char* name; double W::* member; };
        constexpr Field fields[]{
            {"frenzyRageSource", &W::frenzyRageSource}, {"meleeHitIncPct", &W::meleeHitIncPct},
            {"strikeSplash", &W::strikeSplash}, {"ancestralEverySecond", &W::ancestralEverySecond},
            {"directionalAftershocks", &W::directionalAftershocks}, {"slamAreaPct", &W::slamAreaPct},
            {"ancestralAreaPct", &W::ancestralAreaPct}, {"ancestralDamagePct", &W::ancestralDamagePct},
            {"swordRangeMetres", &W::swordRangeMetres}, {"twoHandRangeMetres", &W::twoHandRangeMetres},
            {"strikeRangeMetres", &W::strikeRangeMetres}, {"forkChancePct", &W::forkChancePct},
            {"cascadeChancePct", &W::cascadeChancePct}, {"extraRepeatChancePct", &W::extraRepeatChancePct},
            {"sealFrequencyPct", &W::sealFrequencyPct}, {"frenzyDoubleChancePct", &W::frenzyDoubleChancePct},
            {"frenzyFirePct", &W::frenzyFirePct}, {"frenzyColdPct", &W::frenzyColdPct},
            {"frenzyLightningPct", &W::frenzyLightningPct}
        };
    }

    MeleeDistanceDamage MeleeDistanceDamage::From(const TargetAilmentHitDamage& hit) noexcept
    {
        if (!hit.isMelee || !hit.conditional) return {};
        const auto it = hit.conditional->groups.find(nearbyMelee);
        if (it == hit.conditional->groups.end()) return {};
        const auto increase = it->second.weaponNodes.meleeHitIncPct;
        if (!(increase > 0.0)) return {};
        MeleeDistanceDamage result;
        result.withinMetres = nearbyMelee.threshold;
        for (std::size_t i = 0; i < hit.basis.byType.size(); ++i) {
            const auto base = hit.basis.byType[i].Average();
            result.normal[i] = base * HitIncreaseDelta(hit.increasedPct[i], increase);
            result.opening[i] = base * HitIncreaseDelta(hit.increasedPct[i], increase + hit.openingBlowDamageIncPct);
        }
        return result;
    }

    bool MeleeDistanceDamage::Apply(DamagePacket& packet, double metres, bool openingBlow) const noexcept
    {
        if (!Active() || !(metres >= 0.0 && metres <= withinMetres)) return false;
        const auto& delta = openingBlow ? opening : normal;
        for (std::size_t i = 0; i < packet.byType.size(); ++i) {
            packet.byType[i].min += delta[i];
            packet.byType[i].max += delta[i];
        }
        return true;
    }

    bool NativeSpellForks::Claim(std::uint32_t handle, float age, bool sameCaster, bool enabled)
    {
        if (!handle || age != 0.0f || !sameCaster ||
            std::ranges::find(shots_, handle, &Shot::handle) != shots_.end()) return false;
        if (shots_.size() >= 512) shots_.pop_front();
        shots_.push_back({handle, enabled});
        return true;
    }

    bool NativeSpellForks::Take(std::uint32_t handle) noexcept
    {
        const auto it = std::ranges::find(shots_, handle, &Shot::handle);
        if (it == shots_.end() || !it->enabled) return false;
        it->enabled = false;
        return true;
    }

    void WeaponPassives::Merge(const WeaponPassives& source)
    {
        for (const auto& f : fields) this->*f.member += source.*f.member;
        spellBaseCritPct = std::max(spellBaseCritPct, source.spellBaseCritPct);
    }

    void WeaponPassives::Describe(std::map<std::string, double>& out) const
    {
        for (const auto& f : fields)
            if (this->*f.member != 0) out.emplace(std::string("weaponNodes.") + f.name, this->*f.member);
        if (spellBaseCritPct != 0) out.emplace("weaponNodes.spellBaseCritPct", spellBaseCritPct);
    }

    bool ParseWeaponPassive(std::string_view line, PassiveStatTotals& out, bool keystone)
    {
        if (!out.choiceRules || keystone) return false;
        // Only the audited 1.0 lines. Unknown qualifiers must not turn into
        // unconditional bonuses, especially the two different eight-second windows.
        struct Row { std::string_view text; double W::* member; double value; };
        static constexpr Row rows[]{
            {"strikes deal splash damage", &W::strikeSplash, 1},
            {"every second slam skill you use yourself is ancestrally boosted", &W::ancestralEverySecond, 1},
            {"every third slam skill that doesn't create fissures which you use yourself causes 3 additional aftershocks ahead and to each side of the initial area", &W::directionalAftershocks, 1},
            {"slam skills have 8% increased area of effect", &W::slamAreaPct, 8},
            {"30% increased area of effect of ancestrally boosted attacks", &W::ancestralAreaPct, 30},
            {"4% increased area of effect of ancestrally boosted attacks", &W::ancestralAreaPct, 4},
            {"ancestrally boosted attacks deal 8% increased damage", &W::ancestralDamagePct, 8},
            {"+0.1 metres to melee strike range with swords", &W::swordRangeMetres, 0.1},
            {"+0.3 metres to melee strike range with two handed weapons", &W::twoHandRangeMetres, 0.3},
            {"cascadable spells have 20% chance to echo", &W::cascadeChancePct, 20},
            {"repeatable spells have 20% chance to repeat an additional time", &W::extraRepeatChancePct, 20},
            {"sealed skills have 10% increased seal gain frequency", &W::sealFrequencyPct, 10},
            {"sealed skills have 25% increased seal gain frequency", &W::sealFrequencyPct, 25},
            {"benefits from consuming frenzy charges for your skills have 50% chance to be doubled", &W::frenzyDoubleChancePct, 50},
            {"skills that have consumed a frenzy charge gain 15% of damage as extra fire damage", &W::frenzyFirePct, 15},
            {"skills that have consumed a frenzy charge gain 15% of damage as extra cold damage", &W::frenzyColdPct, 15},
            {"skills that have consumed a frenzy charge gain 15% of damage as extra lightning damage", &W::frenzyLightningPct, 15},
        };
        for (const auto& row : rows) {
            if (line != row.text) continue;
            out.weaponNodes.*row.member += row.value;
            return true;
        }
        if (line == "base critical hit chance for spells is 15%") {
            out.weaponNodes.spellBaseCritPct = 15;
            return true;
        }

        PassivePredicate pred{};
        PassiveStatTotals bonus;
        if (line == "gain 5 rage on melee hit if you've spent a frenzy charge recently") {
            pred = { PC::ConsumedFrenzy, kRecentlySeconds };
            out.weaponNodes.frenzyRageSource = 1;
            bonus.ragePerMeleeHit = 5;
        } else if (line == "12% increased attack damage for each different non-instant spell you've used in the past 8 seconds") {
            pred = { PC::DifferentNonInstantSpells, kDifferentSpellWindow };
            bonus.incAttackDamagePct = 12;
        } else if (line == "15% increased melee damage if you've dealt a projectile attack hit in the past eight seconds") {
            pred = { PC::ProjectileAttackHit, 8.0 };
            bonus.incMeleeDamagePct = 15;
        } else if (line == "+0.4 metres to melee strike range if you've dealt a projectile attack hit in the past eight seconds") {
            pred = { PC::ProjectileAttackHit, 8.0 };
            bonus.weaponNodes.strikeRangeMetres = 0.4;
        } else if (line == "projectiles have 25% chance to fork if you've dealt a melee hit in the past eight seconds") {
            pred = { PC::MeleeHit, 8.0 };
            bonus.weaponNodes.forkChancePct = 25;
        } else if (line == "15% increased melee damage with hits on targets within 2 metres" ||
                   line == "40% increased melee damage with hits on targets within 2 metres") {
            pred = nearbyMelee;
            bonus.weaponNodes.meleeHitIncPct = line.starts_with("15%") ? 15 : 40;
        } else return false;
        auto groups = out.conditional ? std::make_shared<ConditionalPassives>(*out.conditional) :
            std::make_shared<ConditionalPassives>();
        groups->groups[pred].Merge(bonus);
        groups->hasTargetDamage |= pred.kind == PC::TargetDistance;
        out.conditional = std::move(groups);
        return true;
    }
}
