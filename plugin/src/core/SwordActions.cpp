#include "core/SwordActions.h"

#include "core/DataPack.h"
#include "core/DamageConversion.h"
#include "core/PowerSkills.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace SkyrimPoE::Core::SwordSkills
{
    namespace
    {
        unsigned Whole(double n) noexcept
        {
            return n > 0 && n <= 255 && n == std::floor(n) ? static_cast<unsigned>(n) : 0;
        }

        template<class... T> bool PositiveValues(T... values) noexcept
        {
            return ((values > 0 && std::isfinite(values)) && ...);
        }
    }

    std::optional<ActionData> ActionData::Read(const SkillEffectDefinition& def, std::uint8_t level,
        double area, double durationMult)
    {
        if (!level) return {};
        const auto* main = def.FindStatSet(1);
        const auto* row = def.GetCalculationRow(level);
        if (!main || !main->GetLevel(level) || !row || !PositiveValues(area, durationMult)) return {};
        const auto get = [level](const SkillStatSetDefinition* s, const char* name) {
            return s ? s->GetEffectiveStat(level, name) : 0.0;
        };
        const auto stat = [&](const char* name) { return get(main, name); };
        const auto damage = [level](const SkillStatSetDefinition* s) {
            const auto* r = s ? s->GetLevel(level) : nullptr;
            return r ? r->baseMultiplier.value_or(0) : 0.0;
        };
        const auto radiusOf = [&](const SkillStatSetDefinition* set) {
            return get(set, "active_skill_base_area_of_effect_radius");
        };
        const auto* second = def.FindStatSet(2);
        ActionData a{};
        a.kind = ActionOf(def.id);
        a.attack = row->baseMultiplier;
        a.radius = radiusOf(main);
        a.duration = stat("base_skill_effect_duration") * durationMult / 1000;
        a.cooldown = row->cooldown;
        a.addedTime = stat("additional_weapon_base_attack_time_ms") / 1000;
        switch (a.kind) {
        case Action::Dash:
            a.range = stat("base_melee_dash_range");
            a.consumePct = stat("sword_dash_consume_%_of_blood_loss");
            a.lossPct = stat("sword_dash_%_consumed_blood_loss_to_deal_as_life_loss");
            a.lossPerSecondPct = stat("sword_dash_blood_loss_percent_of_max_life_consumed_to_apply_1_sec_life_loss");
            a.windMorePct = stat("active_skill_consume_wind_blade_with_magnitude_+%_final_on_hit");
            a.killCharges = { Whole(stat("skill_grant_X_frenzy_charges_against_normal_and_magic_monsters")),
                Whole(stat("skill_grant_X_frenzy_charges_against_rare_monsters")),
                Whole(stat("skill_grant_X_frenzy_charges_against_unique_monsters")) };
            if (!PositiveValues(a.attack, a.radius, a.range, a.consumePct, a.lossPct, a.lossPerSecondPct,
                    a.windMorePct, a.killCharges[0], a.killCharges[1], a.killCharges[2])) return {};
            break;
        case Action::Herald:
            a.bleedMore = stat("herald_of_blood_bleeding_effect_granted_+%");
            a.lossPct = get(second, "skill_herald_bleeding_enemies_explode_for_%_blood_loss_as_unscalable_physical_damage");
            a.minimum = get(second, "main_hand_weapon_minimum_physical_damage");
            a.maximum = get(second, "main_hand_weapon_maximum_physical_damage");
            a.radius = radiusOf(second);
            if (const auto* proc = second ? second->GetLevel(level) : nullptr)
                a.critChance = proc->critChance.value_or(0);
            if (!PositiveValues(a.bleedMore, a.lossPct, a.minimum, a.maximum, a.radius, a.critChance) ||
                a.maximum < a.minimum) return {};
            break;
        case Action::Shock: {
            const auto* fx = def.FindAdditionalEffect("ChargedArcBoltsPlayer");
            const auto* bolt = fx ? fx->GetLevel(level) : nullptr;
            const auto* set = fx ? fx->FindStatSet(1) : nullptr;
            if (!bolt || !set) return {};
            a.attack = bolt->baseMultiplier;
            a.cooldown = bolt->cooldown;
            a.chains = Whole(get(set, "number_of_chains"));
            a.count = Whole(get(set, "base_number_of_projectiles"));
            a.glory = stat("active_skill_requires_X_glory");
            a.gloryGain = stat("active_skill_hundred_times_generates_glory_per_shock") / 100;
            a.minimum = stat("attack_minimum_added_lightning_damage") + stat("skill_buff_minimum_added_attack_lightning_damage_to_grant");
            a.maximum = stat("attack_maximum_added_lightning_damage") + stat("skill_buff_maximum_added_attack_lightning_damage_to_grant");
            if (!PositiveValues(a.attack, a.cooldown, a.chains, a.count, a.duration, a.glory, a.gloryGain, a.maximum) ||
                a.minimum < 0 || a.maximum < a.minimum) return {};
            break;
        }
        case Action::Winds: {
            const auto* fx = def.FindAdditionalEffect("SlicingWindsShockwavePlayer");
            const auto* wave = fx ? fx->GetLevel(level) : nullptr;
            const auto* set = fx ? fx->FindStatSet(1) : nullptr;
            if (!wave || !set) return {};
            a.attack = wave->baseMultiplier;
            a.radius = radiusOf(set);
            a.angle = get(set, "charged_staff_cone_angle");
            a.width = get(set, "charged_staff_bonus_width");
            a.windStacks = Whole(stat("apply_x_wind_blade_stacks_on_hit"));
            a.duration = stat("charged_sword_buff_duration_per_stack_ms") * durationMult / 1000 *
                (1 + stat("skill_effect_duration_+%") / 100);
            a.minimum = stat("skill_charged_sword_buff_minimum_physical_damage");
            a.maximum = stat("skill_charged_sword_buff_maximum_physical_damage");
            if (!PositiveValues(a.attack, a.radius, a.angle, a.width, a.windStacks, a.duration, a.maximum) ||
                a.minimum < 0 || a.maximum < a.minimum || stat("active_skill_requires_X_frenzy_charges") != 1) return {};
            break;
        }
        case Action::Echo:
            a.count = Whole(stat("skill_echoing_strikes_spawn_x_duplicants"));
            a.perCharge = Whole(stat("skill_echoing_strikes_spawn_x_duplicants_per_frenzy_charge_consumed"));
            a.duration = stat("base_osm_duration") / 1000;
            a.attack = 0.5 * (1 + stat("skill_echoing_strikes_duplicant_damage_+%_final") / 100);
            a.range = 1 + stat("skill_echoing_strikes_duplicant_min_action_distance_+%") / 100;
            if (!PositiveValues(a.count, a.perCharge, a.duration, a.attack, a.range) ||
                stat("active_skill_requires_X_frenzy_charges") != 1) return {};
            break;
        case Action::Conduit:
            if (!PositiveValues(a.attack, a.radius, a.duration) ||
                stat("active_skill_base_physical_damage_%_to_convert_to_lightning") != 100) return {};
            break;
        case Action::Earthrend: {
            const auto* fx = def.FindAdditionalEffect("TriggeredBladePillarPlayer");
            const auto* blade = fx ? fx->FindStatSet(1) : nullptr;
            const auto* zap = fx ? fx->FindStatSet(2) : nullptr;
            a.range = stat("plunging_blade_minimum_target_distance");
            a.readiedAttack = damage(second);
            a.readiedRadius = radiusOf(second);
            a.pillarDamage = damage(blade);
            a.zapDamage = damage(zap);
            a.pillarRadius = radiusOf(blade);
            a.chargedRadius = radiusOf(zap);
            a.duration = get(blade, "base_skill_effect_duration") * durationMult / 1000;
            a.chargedSeconds = get(blade, "base_secondary_skill_effect_duration") * durationMult / 1000;
            a.limit = Whole(get(blade, "base_maximum_number_of_blade_pillars_allowed"));
            a.count = Whole(get(zap, "blade_pillar_number_of_beams_to_create"));
            a.interval = get(zap, "blade_pillar_beam_frequency_ms") / 1000;
            if (!PositiveValues(a.attack, a.range, a.readiedAttack, a.readiedRadius, a.pillarDamage, a.zapDamage,
                    a.pillarRadius, a.chargedRadius, a.duration, a.chargedSeconds, a.limit, a.count, a.interval)) return {};
            break;
        }
        case Action::Gladiator:
        case Action::Bloodied: {
            a.burst = damage(second);
            a.burstRadius = radiusOf(second);
            a.range = stat("melee_range_+");
            a.stunMore = stat("active_skill_hit_damage_stun_multiplier_+%_final");
            a.bleedMore = stat("active_skill_bleeding_effect_+%_final");
            a.extraHandHits = Whole(stat("display_hits_X_additional_times_while_dual_wielding"));
            if (!PositiveValues(a.attack, a.range, a.burst, a.burstRadius)) return {};
            if (a.kind == Action::Bloodied) break;
            const auto* disk = def.FindStatSet(3);
            const double ms = get(disk, "base_skill_effect_duration");
            a.disk = { damage(disk), area, radiusOf(disk), get(disk, "sand_disk_final_area_of_effect_+%_final"),
                ms, ms * durationMult, get(disk, "sand_disk_hit_frequency_ms") };
            a.count = Whole(get(disk, "sand_disk_base_number_of_disks_to_create"));
            if (!PositiveValues(a.count, a.disk.attackMultiplier, a.disk.intervalMs, a.disk.baseRadius, a.disk.durationMs)) return {};
            break;
        }
        default: return {};
        }
        return a;
    }

    double ActionData::UseSeconds(double weaponRate, double speed) const noexcept
    {
        const double base = 1.0 / (PositiveValues(weaponRate) ? weaponRate : 1.0) + addedTime;
        return std::clamp(base / (PositiveValues(speed) ? speed : 1.0), 0.08, 5.0);
    }

    double CullThreshold(MonsterRarity rarity, bool unique) noexcept
    {
        return unique ? 0.05 : rarity == MonsterRarity::Rare ? 0.10 : rarity == MonsterRarity::Magic ? 0.20 : 0.35;
    }

    double PrimedThreshold(MonsterRarity rarity, bool unique) noexcept
    {
        return unique ? 0.70 : rarity == MonsterRarity::Rare ? 0.60 : rarity == MonsterRarity::Magic ? 0.50 : 0.40;
    }

    unsigned DashCharges(const ActionData& data, MonsterRarity rarity, bool unique) noexcept
    {
        return data.killCharges[unique ? 2 : rarity == MonsterRarity::Rare ? 1 : 0];
    }

    void WindBlades::Add(double physicalHit, unsigned stacks) noexcept
    {
        if (!PositiveValues(physicalHit, stacks)) return;
        for (unsigned i = 0; i < std::min(stacks, 10u); ++i) {
            auto slot = std::ranges::min_element(stored);
            *slot = std::max(*slot, physicalHit * 0.20);
        }
        remaining = 2;
    }

    double WindBlades::Release(double morePct) noexcept
    {
        double total = 0;
        for (double n : stored) total += n;
        *this = {};
        return total * std::max(0.0, 1 + morePct / 100);
    }

    double WindBlades::Advance(double dt) noexcept
    {
        if (PositiveValues(dt) && remaining > 0 && (remaining -= dt) <= 0.0) return Release();
        return 0;
    }

    DashLoss DashLoss::From(const ActionData& data, double consumed, double maximumHealth) noexcept
    {
        if (!PositiveValues(consumed, maximumHealth, data.lossPerSecondPct, data.lossPct)) return {};
        return { (consumed / maximumHealth) * 100 / data.lossPerSecondPct, consumed * data.lossPct / 100 };
    }

    double DashLoss::Advance(double dt) noexcept
    {
        if (!PositiveValues(dt, remaining, amount)) return 0;
        const double elapsed = std::min(dt, remaining);
        const double lost = amount * (elapsed / remaining);
        remaining -= elapsed;
        amount -= lost;
        return lost;
    }

    bool BoltPool::Take() noexcept
    {
        if (!available) return false;
        --available;
        return true;
    }

    void BoltPool::Advance(double dt, double cooldown) noexcept
    {
        if (!PositiveValues(dt, cooldown) || available == kMax) return;
        elapsed += dt;
        while (available < kMax && elapsed + 1e-10 >= cooldown) {
            elapsed -= cooldown;
            ++available;
        }
        if (available == kMax) elapsed = 0;
    }

    bool CanEcho(bool nativePower, const SkillEffectDefinition* gem)
    {
        if (!gem) return !nativePower;
        return gem->skillTypes.contains("Strike") && !gem->skillTypes.contains("HasUsageCondition");
    }

    unsigned ActionData::StrikeHits(bool paired) const noexcept
    {
        if (kind == Action::Gladiator) return 2;
        return kind == Action::Bloodied ? 2 + (paired ? extraHandHits : 0) : 0;
    }

    unsigned ActionData::StrikePortion(unsigned hitIndex) const noexcept
    {
        // 1.0.1 ActiveSkills 1157 is one whirl with both swords (as in Engage).
        // 1155 has consecutive slashes plus an explicit extra hit while paired.
        return kind == Action::Bloodied ? hitIndex + 1 : 1;
    }

    unsigned AncestralEchoes::Take(unsigned portion) noexcept
    {
        if (!Pending(portion)) return 0;
        lastPortion = portion;
        return spirits;
    }

    std::size_t AncestralEchoes::TargetIndex(unsigned echo, std::size_t primary, std::size_t count) noexcept
    {
        // The original target may have moved or died before the next tick.
        // Match native strikes: nearest alternatives first, then the primary.
        if (!count) return 0;
        const auto index = echo % count;
        if (index < primary) return index;
        return index + 1 < count ? index + 1 : primary;
    }

    EchoChoice ChooseEcho(std::uint64_t swing, std::uint64_t last, std::uint64_t reserved,
        EchoRole role, bool active) noexcept
    {
        if (!swing) return EchoChoice::Skip;
        if (swing == reserved)
            return role == EchoRole::EngageMain ? EchoChoice::Replace : EchoChoice::Skip;
        if (!active || swing == last) return EchoChoice::Skip;
        return role == EchoRole::PairedLeft ? EchoChoice::Reserve : EchoChoice::Emit;
    }

    double EchoBasis::OpeningLife(const PassiveFlags& life) const noexcept
    {
        return IsOpening(life) ? conditions.openingLife : 0.0;
    }

    void EchoBasis::Finish(DamagePacket& hit, DamagePacket& ailments, double metres, double repeat, bool parried) const noexcept
    {
        support.ApplyCloseCombat(metres, hit, ailments);
        const auto scale = [&](DamagePacket& packet, double factor) {
            if (rolls) {
                for (std::size_t i = 0; i < packet.byType.size(); ++i) {
                    auto& range = packet.byType[i];
                    const auto value = std::lerp(range.min, range.max, (*rolls)[i]);
                    range = { value, value };
                }
            }
            DamageTypeValues factors;
            factors.fill(factor * repeat);
            ScaleDamagePacket(packet, factors);
        };
        scale(hit, hitScale * (checkParry && parried ? 1.5 : 1.0));
        scale(ailments, ailmentScale);
    }

    EchoOrigin EchoOrigin::Capture(std::shared_ptr<const StatSnapshot> stats, SkillAilmentModifiers modifiers,
        WarcryEmpowerment warcry, const DamageTypeValues* penetration, double igniteChancePct, bool native)
    {
        // Per-target dealt damage is determined by the echo itself.
        modifiers.damageDealtPoe.reset();
        EchoOrigin origin{ std::move(stats), modifiers, warcry, {}, igniteChancePct, native };
        if (penetration) origin.penetration = *penetration;
        return origin;
    }

    void Empowerment::Activate(const ActionData& data, unsigned charges) noexcept
    {
        if (data.kind == Action::Shock) {
            stacks = 1;
            remaining = data.duration;
        } else if (charges && charges <= 255 && data.kind == Action::Winds) {
            stacks += charges;
            remaining += data.duration * charges;
        } else if (charges && charges <= 255 && data.kind == Action::Echo) {
            stacks = data.count + data.perCharge * charges;
            remaining = data.duration;
        }
    }

    bool Empowerment::Advance(double dt) noexcept
    {
        if (PositiveValues(dt) && (remaining -= dt) <= 0) *this = {};
        return remaining > 0 && stacks;
    }

    unsigned Empowerment::TakeEchoes() noexcept
    {
        const auto n = remaining > 0 ? stacks : 0u;
        *this = {};
        return n;
    }
}
