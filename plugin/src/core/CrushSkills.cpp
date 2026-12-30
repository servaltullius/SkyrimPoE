#include "core/CrushSkills.h"

#include "core/DataPack.h"
#include "core/NativeBinding.h"
#include "core/StatEngine.h"
#include "core/WeaponPassives.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace SkyrimPoE::Core::CrushSkills
{
    namespace
    {
        constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

        template <class... Values> bool Positive(Values... v) noexcept
        {
            return ((v > 0 && std::isfinite(v)) && ...);
        }

        unsigned Count(double value) noexcept
        {
            return value >= 1 && value <= 64 && std::floor(value) == value ? static_cast<unsigned>(value) : 0;
        }

        bool ValidRange(DamageRange range) noexcept
        {
            return Positive(range.min, range.max) && range.min <= range.max;
        }
    }

    SlamSupports SlamSupports::Read(const SkillSlot& slot, const DataPack& pack, const StatSnapshot* requirements)
    {
        if (!slot.occupied || !IsSlam(Identify(slot.gem.gemId))) return {};
        // Native bindings have no socket count. Enforce the actual gem's limit
        // before borrowing their support-family, level and requirement checks.
        auto binding = slot;
        auto& sockets = binding.gem.socketedGems;
        if (sockets.size() > binding.gem.socketCount) sockets.resize(binding.gem.socketCount);
        binding.gem.gemId = FormatAttackBindingId(NativeAttackKind::MeleeSlam);
        const auto aug = ComputeNativeAttackAugment(binding, pack, 1, {}, requirements);
        return { aug.aftershockChancePct, aug.ancestralBoostIntervalSec };
    }

    Ancestral Ancestral::ForUse(Kind kind, bool granted, bool avatar, bool recall) noexcept
    {
        const bool strike = kind == Kind::ArmourBreaker;
        const bool boost = !recall && (strike || IsSlam(kind)) && (granted || avatar);
        return { boost, boost && avatar, boost && strike ? 2u : 0u,
            boost && !strike ? 1.3 : 1.0 };
    }

    void Ancestral::ApplySpecial(DamagePacket& raw, SupportDamage& support, const WeaponPassives& nodes) const noexcept
    {
        if (avatarFire) ConvertFire(raw, 1.0);
        if (boosted) support.linkedDamageIncPct += nodes.ancestralDamagePct;
    }

    bool Compatible(Kind kind, WeaponClassification main, WeaponClassification off, bool shield, double localArmour) noexcept
    {
        using W = SkyrimWeaponKind;
        if ((shield && (IsTwoHanded(main.kind) || IsMeleeWeapon(off.kind))) ||
            IsTwoHanded(off.kind) || off.kind == W::Staff) return false;
        if (kind == Kind::MagmaBarrier) return shield;
        if (kind == Kind::ResonatingShield)
            return shield && !IsTwoHanded(main.kind) && IsMeleeWeapon(main.kind) && Positive(localArmour);
        if (kind == Kind::None || !Mace(main)) return false;
        return !IsMeleeWeapon(off.kind) || (main.kind == W::OneHandMace && off.kind == W::OneHandMace && !off.isWarhammer);
    }

    DamageRange Shield::Damage(double localArmour, double localEvasion) const noexcept
    {
        // The two item stats have separate breakpoints. Never round their sum.
        const double a = Positive(localArmour) ? std::floor(localArmour / 15) : 0;
        const double e = Positive(localEvasion) ? std::floor(localEvasion / 15) : 0;
        return { base.min + a * armour.min + e * evasion.min, base.max + a * armour.max + e * evasion.max };
    }

    bool Shield::InCone(double forward, double sideways) const noexcept
    {
        if (!Positive(angle) || angle > 360 || !std::isfinite(forward) || !std::isfinite(sideways)) return false;
        return forward >= std::hypot(forward, sideways) * std::cos(angle * std::numbers::pi / 360);
    }

    double Shield::Interval(double speed) const noexcept
    {
        if (!Positive(cycle, speed)) return 0;
        return cycle / speed;
    }

    std::optional<Skill> Skill::Read(const SkillEffectDefinition& def, std::uint8_t level)
    {
        if (!level || level > 40) return {};
        const auto* row = def.GetCalculationRow(level);
        const auto* primary = def.FindStatSet(1);
        Skill out;
        out.kind = Identify(def.id);
        if (!row || !primary || !primary->GetLevel(level) || out.kind == Kind::None) return {};
        const auto stat = [=](const char* key, double fallback = kMissing) {
            return primary->GetEffectiveStat(level, key, row->GetStat(key, fallback));
        };
        const auto* second = def.FindStatSet(2);
        const auto* secondary = second ? second->GetLevel(level) : nullptr;
        if (out.kind == Kind::MagmaBarrier) {
            const auto* spray = def.FindAdditionalEffect("MagmaSprayPlayer");
            const auto* burst = spray ? spray->FindStatSet(1) : nullptr;
            const auto* detail = spray ? spray->GetLevel(level) : nullptr;
            if (!detail || !burst || !burst->GetLevel(level)) return {};
            const auto v = [=](const char* key) { return burst->GetEffectiveStat(level, key, detail->GetStat(key, kMissing)); };
            out.attack = detail->baseMultiplier;
            out.radius = v("active_skill_base_area_of_effect_radius");
            auto& shield = out.shield;
            shield.angle = v("igneous_shield_explosion_angle_degrees");
            shield.crit = detail->critChance;
            shield.cycle = stat("base_cooldown_modifiable_repeat_interval_ms") / 1000;
            shield.blockInc = stat("skill_igneous_shield_grants_block_chance_+%");
            shield.base = { v("off_hand_weapon_minimum_fire_damage"), v("off_hand_weapon_maximum_fire_damage") };
            shield.armour = { v("off_hand_minimum_added_fire_damage_per_15_shield_armour"),
                v("off_hand_maximum_added_fire_damage_per_15_shield_armour") };
            shield.evasion = { v("off_hand_minimum_added_fire_damage_per_15_shield_evasion"),
                v("off_hand_maximum_added_fire_damage_per_15_shield_evasion") };
            if (!Positive(out.attack, out.radius, shield.angle, shield.crit, shield.cycle, shield.blockInc) ||
                !ValidRange(shield.base) || !ValidRange(shield.armour) || !ValidRange(shield.evasion) || shield.angle > 360) return {};
            return out;
        }
        out.attack = row->baseMultiplier;
        if (!Positive(out.attack)) return {};
        if (out.kind != Kind::ResonatingShield) {
            out.addedTime = stat("additional_weapon_base_attack_time_ms") / 1000;
            if (!Positive(out.addedTime)) return {};
        }
        if (out.kind != Kind::ArmourBreaker) {
            out.radius = stat("active_skill_base_area_of_effect_radius");
            if (!Positive(out.radius)) return {};
        }
        if (IsSlam(out.kind)) {
            out.dualDamage = 1 + stat("active_skill_damage_+%_final_while_dual_wielding", 0) / 100;
            if (!Positive(out.dualDamage)) return {};
            if (out.kind != Kind::LeapSlam) {
                if (!secondary || !secondary->baseMultiplier) return {};
                out.secondary = *secondary->baseMultiplier;
                out.secondaryRadius = second->GetEffectiveStat(level, out.kind == Kind::Sunder ?
                    "active_skill_base_secondary_area_of_effect_radius" : "active_skill_base_area_of_effect_radius");
                if (!Positive(out.secondary, out.secondaryRadius)) return {};
            }
        }
        switch (out.kind) {
        case Kind::Sunder:
            out.accuracyPenalty = 1 + stat("accuracy_range_penalty_+%", 0) / 100;
            out.growth = stat("sunder_wave_radius_+_per_step");
            out.count = Count(stat("sunder_wave_max_steps"));
            out.limit = Count(stat("sunder_shockwave_limit_per_cascade"));
            if (!Positive(out.growth, out.count, out.limit) || stat("sunder_armor_break_extra_magnitude") != 25) return {};
            break;
        case Kind::Earthshatter:
            out.reach = stat("attack_maximum_action_distance_+");
            out.limit = Count(stat("spike_slam_max_spikes"));
            out.duration = stat("base_skill_effect_duration") / 1000;
            out.perSpike = stat("earthshatter_damage_+%_final_per_spike", 0);
            if (!Positive(out.duration, out.limit, out.reach) || !(out.perSpike >= 0) || !std::isfinite(out.perSpike)) return {};
            break;
        case Kind::LeapSlam:
            out.minimumTime = stat("skill_minimum_use_time_ms") / 1000;
            out.distanceTime = stat("skill_added_attack_time_by_distance_ms") / 1000;
            out.stunMore = stat("active_skill_hit_damage_stun_multiplier_+%_final");
            out.payOffStun = stat("active_skill_consume_enemy_fully_broken_armour_to_gain_hit_damage_stun_multiplier_+%");
            out.payOffDamage = stat("active_skill_damage_+%_final_vs_fully_broken_armour", 0);
            if (!Positive(out.minimumTime, out.distanceTime, out.stunMore, out.payOffStun) ||
                !(out.payOffDamage >= 0) || !std::isfinite(out.payOffDamage)) return {};
            break;
        case Kind::ArmourBreaker:
            out.reach = stat("melee_conditional_step_distance");
            out.armourBreak = stat("apply_X_armour_break_on_hit") * (1 + stat("armour_breaker_armour_break_amount_+%_final", 0) / 100);
            if (!Positive(out.armourBreak, out.reach)) return {};
            break;
        case Kind::ResonatingShield:
            out.armourBreak = stat("apply_X_armour_break_on_hit");
            out.breakIncrease = stat("armour_break_amount_+%", 0);
            out.shield.cycle = stat("base_attack_time_ms") / 1000;
            out.shield.crit = row->critChance;
            out.shield.base = { stat("off_hand_weapon_minimum_physical_damage"), stat("off_hand_weapon_maximum_physical_damage") };
            out.shield.armour = { stat("off_hand_minimum_added_physical_damage_per_15_shield_armour"),
                stat("off_hand_maximum_added_physical_damage_per_15_shield_armour") };
            if (!Positive(out.armourBreak, out.shield.cycle, out.shield.crit) ||
                !ValidRange(out.shield.base) || !ValidRange(out.shield.armour) || !row->manaCostPerMinute) return {};
            break;
        case Kind::ForgeHammer: {
            const auto* third = def.FindStatSet(3);
            const auto* recall = third ? third->GetLevel(level) : nullptr;
            if (!recall || !recall->baseMultiplier || !second || stat("forge_hammer_maximum_hammers") != 1) return {};
            out.recoveryIncrease = stat("base_cooldown_speed_+%", 0);
            out.reach = stat("attack_maximum_action_distance_+");
            out.recallSpeed = 1 + third->GetEffectiveStat(level, "supplementary_stat_container_attack_speed_+%_final") / 100;
            out.recall = *recall->baseMultiplier;
            out.limit = Count(stat("forge_hammer_base_maximum_number_of_fissures"));
            out.count = Count(stat("base_number_of_fissures"));
            out.hammerSpeed = stat("forge_hammer_hammer_speed");
            out.duration = stat("base_skill_effect_duration") / 1000;
            out.fissureDuration = second->GetEffectiveStat(level, "base_skill_effect_duration") / 1000;
            out.fire = stat("active_skill_base_physical_damage_%_to_convert_to_fire") / 100;
            out.fissureFire = second->GetEffectiveStat(level, "active_skill_base_physical_damage_%_to_convert_to_fire") / 100;
            out.aftershock = 1 + second->GetEffectiveStat(level, "active_skill_aftershock_damage_+%_final", kMissing) / 100;
            if (!Positive(out.recall, out.reach, out.recallSpeed, out.limit, out.count, out.hammerSpeed, out.duration, out.fissureDuration,
                    out.fire, out.fissureFire, out.aftershock, row->cooldown) ||
                out.count > out.limit || out.fire > 1 || out.fissureFire > 1) return {};
            break;
        }
        default: return {};
        }
        return out;
    }

    double Skill::Time(double weaponRate, double speed, double distanceFraction) const noexcept
    {
        if (IsShield(kind)) return shield.Interval(speed);
        if (!Positive(weaponRate, speed) || !std::isfinite(distanceFraction)) return 0;
        const double period = 1 / weaponRate + addedTime + distanceTime * std::clamp(distanceFraction, 0.0, 1.0);
        return std::max(minimumTime, period / speed);
    }

    double Skill::WaveLength(unsigned step, double areaMod) const noexcept
    {
        return kind == Kind::Sunder && step < count ? PobCalcRadius(radius + growth * step, areaMod) : 0;
    }

    double Skill::WaveReach(double areaMod) const noexcept
    {
        double total = 0;
        for (unsigned i = 0; i < count; ++i) total += WaveLength(i, areaMod);
        return total;
    }

    double Skill::SpikeMultiplier(unsigned pillars) const noexcept
    {
        return 1.0 + std::min(pillars, limit) * perSpike / 100;
    }

    double Skill::StunBonus(bool broken) const noexcept
    {
        return broken ? (100 + stunMore) * (1 + payOffStun / 100) - 100 : stunMore;
    }

    ContactArea Skill::Contact(double areaMod, const WeaponPassives& nodes, bool twoHand) const noexcept
    {
        if (kind != Kind::ArmourBreaker || !Positive(areaMod, reach)) return {};
        // Armour Breaker has Area and a conditional step distance, but no
        // independent burst in its stat set. Use that distance for contact.
        // Splash is the same optional 1.5 m strike passive as a weapon hit.
        const double splash = nodes.StrikeSplashMultiplier(true, 0);
        return { PobCalcRadius(reach + 10 * nodes.AddedRange(false, twoHand), areaMod),
            splash > 0 ? PobCalcRadius(15, areaMod) : 0, splash };
    }

    void ConvertFire(DamagePacket& raw, double fraction) noexcept
    {
        if (!(fraction > 0 && fraction <= 1)) return;
        auto& physical = raw.byType[static_cast<std::size_t>(DamageType::Physical)];
        auto& fire = raw.byType[static_cast<std::size_t>(DamageType::Fire)];
        fire.min += physical.min * fraction;
        fire.max += physical.max * fraction;
        physical.min *= 1 - fraction;
        physical.max *= 1 - fraction;
    }

    bool Wave::Touch(std::uint32_t id)
    {
        return id && targets.insert(id).second;
    }

    bool Wave::Emit(unsigned limit) noexcept
    {
        if (emitted >= limit) return false;
        ++emitted;
        return true;
    }

    bool Wave::Shock(std::uint32_t source, std::uint32_t id)
    {
        return source && id && source != id && bursts.insert(id).second;
    }

    void Imbuement::Advance(std::uint64_t instance, std::uint32_t item, double dt, double interval) noexcept
    {
        if (!instance || !item || !Positive(interval)) {
            *this = {};
            return;
        }
        if (gem != instance || shield != item) *this = { instance, item };
        if (Positive(dt)) fraction = std::min(1.0, fraction + dt / interval);
    }

    bool Imbuement::Consume(std::uint64_t instance, std::uint32_t item, bool raised) noexcept
    {
        if (!raised || !instance || !item || instance != gem || item != shield || fraction + 1e-9 < 1) return false;
        fraction = 0;
        return true;
    }

    bool Hammer::Recallable(std::uint64_t instance, double now) const noexcept
    {
        return instance && instance == gem && now >= 0 && now < until;
    }

    HammerEnd Hammer::Finish(double now, bool recall, bool warcry) noexcept
    {
        if (!gem || !(now >= 0) || !std::isfinite(now)) return HammerEnd::None;
        if (!recall && !warcry && now < until) return HammerEnd::None;
        gem = 0;
        if (now >= until) return HammerEnd::Expire;
        // An already claimed hammer cannot participate in another event on this frame.
        return recall ? HammerEnd::Recall : HammerEnd::Shatter;
    }

    bool Trace::Contains(Node point, double extra) const noexcept
    {
        if (!Positive(radius) || !(extra >= 0) || !std::isfinite(extra)) return false;
        const double reach = radius + extra;
        return std::ranges::any_of(path, [&](const auto& p) {
            const double x = p.x - point.x, y = p.y - point.y, z = p.z - point.z;
            return x * x + y * y + z * z <= reach * reach;
        });
    }

    bool Trace::Intersects(const Trace& other) const noexcept
    {
        return std::ranges::any_of(path, [&](const auto& p) { return other.Contains(p, radius); });
    }

    std::vector<std::size_t> Propagate(std::span<Trace> traces, Node at, double radius, double now)
    {
        std::vector<std::size_t> queue;
        if (!(now >= 0) || !std::isfinite(now) || !Positive(radius)) return queue;
        const auto enqueue = [&](std::size_t index) {
            traces[index].ready = now + 0.5; // 1.0.1 KeywordPopups.MoltenFissure
            queue.push_back(index);
        };
        const auto available = [&](const Trace& trace) { return now < trace.until && now >= trace.ready; };
        for (std::size_t i = 0; i < traces.size(); ++i) {
            if (available(traces[i]) && traces[i].Contains(at, radius)) enqueue(i);
        }
        for (std::size_t front = 0; front < queue.size(); ++front) {
            for (std::size_t i = 0; i < traces.size(); ++i) {
                if (available(traces[i]) && traces[queue[front]].Intersects(traces[i])) enqueue(i);
            }
        }
        return queue;
    }

    bool LeapSample(double first, double previous, double current) noexcept
    {
        return std::abs(current - first) <= 48 && std::abs(current - previous) <= 20;
    }
}
