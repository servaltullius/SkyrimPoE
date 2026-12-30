#include "core/DaggerSkills.h"

#include "core/DataPack.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SkyrimPoE::Core::DaggerSkills
{
    namespace
    {
        bool Positive(double amount) noexcept { return amount > 0.0 && std::isfinite(amount); }
        unsigned Integer(double amount) noexcept
        {
            return amount >= 1.0 && amount <= 255.0 && amount == std::floor(amount)
                ? static_cast<unsigned>(amount) : 0;
        }
    }

    Kind Identify(std::string_view id) noexcept
    {
        if (id == "gem.Shroud") return Kind::Shroud;
        if (id == "gem.WhirlingBlades") return Kind::Whirl;
        if (id == "gem.Eclipse") return Kind::Eclipse;
        if (id == "gem.BladeOfNight") return Kind::Night;
        if (id == "gem.ShadowAssault") return Kind::Assault;
        if (id == "gem.EtherealKnives") return Kind::Knives;
        if (id == "gem.BladeVortex") return Kind::Vortex;
        if (id == "gem.GrimBargain") return Kind::Bargain;
        return Kind::None;
    }

    bool Allows(Kind kind, WeaponClassification main, WeaponClassification off) noexcept
    {
        if (kind == Kind::Bargain) return true;
        if (kind == Kind::None) return false;
        if (kind == Kind::Eclipse)
            return main.kind == SkyrimWeaponKind::HandToHand || IsMeleeWeapon(main.kind) ||
                main.kind == SkyrimWeaponKind::Bow || main.kind == SkyrimWeaponKind::Crossbow;
        // Dual-weapon snapshots average both weapons. A sword offhand must not lend its
        // base damage to a dagger-only skill. Non-weapon forms include shields and spells.
        return main.kind == SkyrimWeaponKind::OneHandDagger && !main.isWarhammer &&
            (off.kind == SkyrimWeaponKind::NotAWeapon || off.kind == SkyrimWeaponKind::HandToHand ||
                (off.kind == SkyrimWeaponKind::OneHandDagger && !off.isWarhammer));
    }

    bool InPair(WeaponClassification main, WeaponClassification off) noexcept
    {
        return Allows(Kind::Whirl, main) && Allows(Kind::Whirl, off);
    }

    bool Detection::Advance(double dt, double distance, double height, bool unique,
        bool highAlert, bool blind, bool sprinting, bool visible) noexcept
    {
        // The keyword fixes the 30% alert modifier and immediate sprint response.
        // Height, the blind penalty and sweep speed are Skyrim-scale approximations.
        const double reach = (unique ? 14.0 : std::clamp(height / 42.0, 3.0, 9.0)) *
            (highAlert ? 1.30 : 1.0) * (blind ? 0.25 : 1.0);
        if (!visible || !Positive(dt) || !Positive(reach) || !(distance >= 0 && distance <= reach)) {
            *this = {};
            return false;
        }
        travelled += dt * reach / 1.25;
        progress = sprinting ? 1.0 : std::min(1.0, travelled / std::max(0.25, distance));
        return progress >= 1.0;
    }

    bool Skill::Eclipse::Valid() const noexcept
    {
        return Positive(grace) && Positive(lossPerSec) && Positive(step) && Positive(rampPct) &&
            Positive(gloryPct) && gainMult >= 0.0 && gainMult <= 1.0 && std::isfinite(retainPct) && retainPct >= 0.0;
    }

    std::optional<Skill> Skill::Read(const SkillEffectDefinition& def, std::uint8_t level, double durationMult)
    {
        const auto* first = def.FindStatSet(1);
        const auto* row = def.GetCalculationRow(level);
        if (!level || !first || !first->levels.contains(level) || !def.levels.contains(level) || !row || !Positive(durationMult)) return {};
        Skill out;
        out.kind = Identify(def.id);
        const auto value = [&](const char* key) { return first->GetEffectiveStat(level, key); };
        const auto more = [](double pct) { return 1.0 + pct / 100.0; };
        const auto ratio = [&](const char* key) {
            const auto* extra = def.FindAdditionalEffect(key);
            const auto* other = extra ? extra->GetLevel(level) : nullptr;
            return other && Positive(row->baseMultiplier) ? other->baseMultiplier / row->baseMultiplier : 0.0;
        };
        switch (out.kind) {
        case Kind::Shroud:
            out.range = value("shadow_smoke_bomb_travel_distance");
            out.shadeLife = value("skill_shade_base_maximum_life") * more(value("shade_maximum_life_+%"));
            out.radius = value("active_skill_base_area_of_effect_radius");
            out.secondaryRadius = value("active_skill_base_secondary_area_of_effect_radius");
            out.stunMorePct = value("active_skill_hit_damage_stun_multiplier_+%_final");
            out.duration = 6.0 * durationMult;
            if (!Positive(out.shadeLife) || !Positive(out.range) || !Positive(out.radius) ||
                !Positive(out.secondaryRadius) || !(out.secondaryRadius > out.radius) ||
                !Positive(out.stunMorePct) || !Positive(out.duration)) return {};
            break;
        case Kind::Whirl:
        case Kind::Knives:
            out.projectiles = Integer(value("base_number_of_projectiles"));
            out.impaleMorePct = value("active_skill_impale_magnitude_+%_final");
            out.dualProjectilePct = value("active_skill_projectile_count_+%_final_while_dual_wielding");
            if (!out.projectiles || !Positive(out.impaleMorePct) || !Positive(out.dualProjectilePct) ||
                value("inflict_impale_X_times_on_hit") != 1) return {};
            if (out.kind == Kind::Whirl) {
                out.range = value("base_melee_dash_range");
                out.additionalPerDarkness = value("num_additional_projectiles_per_darkness_consumed");
                if (!Positive(out.range) || !Positive(out.additionalPerDarkness)) return {};
            } else {
                const auto* ghost = def.FindStatSet(2);
                const auto* ghostRow = ghost ? ghost->GetLevel(level) : nullptr;
                if (!ghostRow || !ghostRow->baseMultiplier || !Positive(row->baseMultiplier)) return {};
                out.fanDegrees = value("total_projectile_spread_angle_override");
                out.spectralFanDegrees = ghost->GetEffectiveStat(level, "total_projectile_spread_angle_override");
                out.spectralSpeedMult = more(ghost->GetEffectiveStat(level, "active_skill_projectile_speed_+%_final"));
                out.spectralFactor = *ghostRow->baseMultiplier / row->baseMultiplier;
                if (!Positive(out.fanDegrees) || !Positive(out.spectralFanDegrees) ||
                    !(out.spectralFanDegrees < out.fanDegrees) || !Positive(out.spectralFactor)) return {};
            }
            break;
        case Kind::Eclipse:
            out.eclipse.grace = value("eclipse_duration_until_darkness_drain_starts_ms") / 1000;
            out.eclipse.lossPerSec = value("eclipse_base_darkness_drain_per_minute") / 60;
            out.eclipse.step = value("eclipse_darkness_drain_update_delay_ms") / 1000;
            out.eclipse.rampPct = value("eclipse_darkness_drain_+%");
            out.eclipse.gainMult = more(value("darkness_gained_+%_final_from_eclipse_to_grant"));
            out.eclipse.gloryPct = value("active_skill_generates_%_of_darkness_gained_as_glory");
            out.eclipse.retainPct = value("chance_to_retain_40%_of_glory_on_use_%");
            if (!out.eclipse.Valid() || value("active_skill_requires_X_glory") != 100) return {};
            break;
        case Kind::Night: {
            const auto* ambush = def.FindStatSet(2);
            const auto* projection = def.FindStatSet(3);
            const auto* effect = def.FindAdditionalEffect("EngulfedInDarknessPlayer");
            const auto* grasp = effect ? effect->GetLevel(level) : nullptr;
            if (!grasp || !ambush || !projection) return {};
            out.dualHitMult = more(ambush->GetEffectiveStat(level, "active_skill_damage_+%_final_while_dual_wielding"));
            out.ambushSpeedMult = more(ambush->GetEffectiveStat(level, "active_skill_attack_speed_+%_final"));
            out.range = value("base_melee_dash_range");
            out.radius = value("melee_range_+");
            out.secondaryRadius = projection->GetEffectiveStat(level, "melee_range_+");
            out.graspFactor = ratio("EngulfedInDarknessPlayer");
            out.extraChaosPct = value("active_skill_base_all_damage_%_to_gain_as_chaos");
            out.duration = grasp->GetStat("base_skill_effect_duration") / 1000 * durationMult;
            out.remnantSeconds = grasp->GetStat("base_remnant_duration_ms") / 1000;
            out.graspRadius = grasp->GetStat("active_skill_base_area_of_effect_radius");
            if (!Positive(out.range) || !Positive(out.radius) || !Positive(out.secondaryRadius) ||
                !Positive(out.graspRadius) || !Positive(out.graspFactor) || !Positive(out.duration) ||
                !Positive(out.remnantSeconds) || !Positive(out.dualHitMult) || !Positive(out.ambushSpeedMult)) return {};
            break;
        }
        case Kind::Assault: {
            const auto* effect = def.FindAdditionalEffect("ShadowAssaultShadeStabPlayer");
            const auto* stab = effect ? effect->GetLevel(level) : nullptr;
            if (!stab) return {};
            out.range = value("base_melee_dash_range");
            out.shadeLife = value("skill_shade_base_maximum_life");
            out.duration = 6.0 * durationMult * more(value("shade_duration_+%"));
            out.shadeFactor = ratio("ShadowAssaultShadeStabPlayer");
            out.secondaryRadius = stab->GetStat("base_melee_dash_range");
            if (!Positive(out.shadeFactor) || !Positive(out.shadeLife) || !Positive(out.duration) ||
                !Positive(out.range) || !Positive(out.secondaryRadius)) return {};
            break;
        }
        case Kind::Vortex: {
            const auto* storm = def.FindStatSet(2);
            if (!storm || !storm->GetLevel(level)) return {};
            const auto blade = [&](const char* key) { return storm->GetEffectiveStat(level, key); };
            out.range = value("active_skill_base_area_of_effect_radius");
            out.radius = blade("active_skill_base_area_of_effect_radius");
            out.secondaryRadius = blade("active_skill_base_secondary_area_of_effect_radius");
            out.bladeDegreesPerSec = blade("blade_vortex_blade_rotation_degrees_per_second");
            out.maxBlades = Integer(blade("blade_vortex_number_of_segments"));
            out.bladeDurability = blade("blade_vortex_maximum_number_of_hits_per_blade");
            out.bladeNormalCost = more(blade("blade_vortex_blade_hits_vs_normal_and_magic_monsters_use_+%_durability"));
            out.bladeSpectralPct = blade("blade_vortex_spectral_blades_gain_damage_%_as_chaos");
            out.bladePoisonPct = blade("blade_vortex_poisoned_blades_have_poison_effect_+%_final");
            if (!Positive(out.range) || !Positive(out.radius) || !Positive(out.secondaryRadius) ||
                !Positive(out.bladeDegreesPerSec) || !Positive(out.bladeDurability) || !Positive(out.bladeNormalCost) ||
                !out.maxBlades || out.maxBlades > Orbit::kLimit || !row->manaCostPerMinute ||
                value("blade_vortex_number_of_extractions_per_use_time") != 1) return {};
            break;
        }
        case Kind::Bargain:
            out.regenPerSec = value("skill_buff_grants_base_darkness_regeneration_per_minute_if_have_crit_recently") / 60;
            out.countExtraPct = value("skill_buff_grants_skills_count_as_consuming_darkness_amount_+%");
            if (!Positive(out.regenPerSec) || !Positive(out.countExtraPct)) return {};
            break;
        default: return {};
        }
        return out;
    }

    unsigned StrikeStep::Count(Kind kind, bool ambush) noexcept
    {
        if (kind == Kind::Assault) return ambush ? 1u : 3u;
        return kind == Kind::Night ? 1u : 0u;
    }

    StrikeStep StrikeStep::At(Kind kind, bool ambush, bool dual, bool boosted, unsigned step) noexcept
    {
        if (step >= Count(kind, ambush)) return {};
        const bool last = kind == Kind::Assault && (ambush || step == 2);
        const bool both = dual && (kind == Kind::Night ? ambush : step == 0 || last);
        return { boosted ? 2u : 0u, both, last, ambush };
    }

    unsigned Skill::Count(bool dual, unsigned darkness, unsigned linkedCount) const noexcept
    {
        if (kind != Kind::Whirl && kind != Kind::Knives) return 0;
        const double base = static_cast<double>(linkedCount ? linkedCount : projectiles) +
            (kind == Kind::Whirl ? darkness * additionalPerDarkness : 0.0);
        const double scaled = base * (dual ? 1.0 + dualProjectilePct / 100.0 : 1.0);
        return Positive(scaled) ? static_cast<unsigned>(std::clamp(std::floor(scaled + 1e-6), 1.0, 128.0)) : 0;
    }

    void WeaponContact::Begin(Ambush ambush, bool projectile) noexcept
    {
        // Limit a missed swing to the current animation, and a shot to a short
        // flight. A new swing or release supersedes an earlier one of that type.
        pending_[projectile ? 1 : 0] = { projectile ? 3.0 : 0.8, ambush.Damage() };
    }

    void WeaponContact::Advance(double dt) noexcept
    {
        if (Positive(dt)) for (auto& event : pending_) event.seconds = std::max(0.0, event.seconds - dt);
    }

    std::optional<double> WeaponContact::Take(bool projectile) noexcept
    {
        auto& event = pending_[projectile ? 1 : 0];
        if (!(event.seconds > 0.0)) return {};
        event.seconds = 0;
        return event.multiplier;
    }

    unsigned Darkness::Current() const noexcept
    {
        return static_cast<unsigned>(std::floor(amount_ + 1e-9));
    }

    bool Darkness::Start(const Skill::Eclipse& rules) noexcept
    {
        if (eclipseActive_ || !Current() || !rules.Valid()) return false;
        eclipse_ = rules;
        eclipseTime_ = 0.0;
        eclipseActive_ = true;
        return true;
    }

    void Darkness::End() noexcept
    {
        eclipseActive_ = false;
        eclipseTime_ = 0;
    }

    void Darkness::NewRage(unsigned rage, unsigned maximum) noexcept
    {
        if (!maximum) return;
        const auto room = maximum > rage ? maximum - rage : 0u;
        amount_ = std::min(amount_, static_cast<double>(room));
        if (amount_ <= 1e-9) End();
    }

    double Darkness::Gain(double amount) noexcept
    {
        if (!Positive(amount)) return 0.0;
        if (eclipseActive_) amount *= eclipse_.gainMult;
        if (!Positive(amount)) return 0.0;
        decayIn_ = 30.0;
        const double before = amount_;
        amount_ = std::min<double>(kMax, before + amount);
        return amount_ - before;
    }

    double Darkness::OnImpale(double now) noexcept
    {
        if (!(now >= 0.0) || !std::isfinite(now) || now + 1e-9 < impaleUnlock_[nextImpale_]) return 0.0;
        impaleUnlock_[nextImpale_] = now + 1.0;
        nextImpale_ = (nextImpale_ + 1) % kMaxImpalesPerSec;
        return Gain(1.0);
    }

    Ambush Darkness::Spend(bool hidden, double countExtraPct) noexcept
    {
        if (!hidden && !eclipseActive_) return {};
        const auto stacks = eclipseActive_ ? kMax : Current();
        if (!eclipseActive_) amount_ = 0;
        const double modifier = std::isfinite(countExtraPct) ? std::clamp(countExtraPct, 0.0, 1000.0) : 0.0;
        return { true, static_cast<unsigned>(std::floor(stacks * (1.0 + modifier / 100.0) + 1e-9)) };
    }

    double Darkness::Advance(double dt) noexcept
    {
        if (!Positive(dt)) return 0.0;
        const double oldGrace = decayIn_;
        decayIn_ = std::max(0.0, decayIn_ - dt);
        if (!eclipseActive_) {
            // No published rate follows the 30s grace. Lose one stack per second.
            amount_ = std::max(0.0, amount_ - std::max(0.0, dt - oldGrace));
            return 0.0;
        }
        // A single long frame crosses the same one-second boundaries as many short
        // frames. Integrate the linear ramp of the drain rate without a dt-sized loop.
        const auto integral = [&](double elapsed) {
            const double t = std::max(0.0, elapsed - eclipse_.grace);
            const double steps = std::floor(t / eclipse_.step);
            return eclipse_.lossPerSec * (t + eclipse_.rampPct / 100.0 *
                steps * (t - 0.5 * eclipse_.step * (steps + 1.0)));
        };
        const double before = integral(eclipseTime_);
        // The base rate alone drains at most thirty stacks. Bound the search even
        // after a suspended process, without advancing the paused shade timers twice.
        const double limit = std::max(eclipseTime_, eclipse_.grace) + amount_ / eclipse_.lossPerSec;
        const double next = std::min(limit, eclipseTime_ + dt);
        const double spent = integral(next) - before;
        if (spent + 1e-9 < amount_) {
            amount_ -= spent;
            eclipseTime_ = next;
            return dt;
        }
        double low = eclipseTime_, high = next;
        for (unsigned i = 0; i < 40; ++i) {
            const double mid = (low + high) / 2.0;
            if (integral(mid) - before < amount_) low = mid;
            else high = mid;
        }
        const double active = std::clamp(high - eclipseTime_, 0.0, dt);
        amount_ = 0.0;
        End();
        return active;
    }

    void Wounds::Add(double now) noexcept
    {
        if (now >= 0.0 && std::isfinite(now)) *std::ranges::min_element(until) = now + 8;
    }

    double Wounds::Factor(double now) const noexcept
    {
        if (!(now >= 0)) return 1;
        return 1.0 + 0.02 * static_cast<double>(std::ranges::count_if(until, [now](double t) { return t > now; }));
    }

    bool Shade::Intercept(double incoming) noexcept
    {
        if (!Alive() || !Positive(incoming)) return false;
        life = std::max(0.0, life - incoming);
        return true;
    }

    bool ShadeContact::Redirect(std::array<Shade, 3>& shades, double incoming, bool hidden) const noexcept
    {
        Shade* closest = nullptr;
        double limit = playerDistance + (hidden ? 6.0 : 0.0);
        for (std::size_t i = 0; i < shades.size(); ++i) {
            if (!shades[i].Alive() || !(metres[i] >= 0.0 && metres[i] <= limit)) continue;
            if (!closest || metres[i] < limit) {
                limit = metres[i];
                closest = &shades[i];
            }
        }
        return closest && closest->Intercept(incoming);
    }

    unsigned NextShade(const std::array<Shade, 3>& shades) noexcept
    {
        unsigned next = 0;
        for (unsigned i = 0; i < shades.size(); ++i) {
            if (!shades[i].Alive()) return i;
            if (shades[i].serial < shades[next].serial) next = i;
        }
        return next;
    }

    bool Orbit::Blade::Use(double cost) noexcept
    {
        if (!Positive(durability) || !Positive(cost)) return false;
        durability -= cost;
        if (durability < 1e-9) durability = 0.0;
        return true;
    }

    unsigned Orbit::Count() const noexcept
    {
        return static_cast<unsigned>(std::ranges::count_if(blades, [](const Blade& b) { return b.durability > 0.0; }));
    }

    bool Orbit::Create(const Skill& skill, bool spectral, bool poisoned) noexcept
    {
        if (!Positive(skill.bladeDurability) || skill.maxBlades > blades.size()) return false;
        // Spread the first blades instead of clustering them on one side of the player.
        for (unsigned i = 0; i < skill.maxBlades; ++i) {
            auto& blade = blades[(i * 19) % skill.maxBlades];
            if (blade.durability > 0.0) continue;
            blade = { skill.bladeDurability, spectral, poisoned };
            return true;
        }
        return false;
    }

    double AttackSeconds(Kind kind, double weaponSpeed, double speedMult) noexcept
    {
        const double base = 1.0 / (Positive(weaponSpeed) ? weaponSpeed : 1.0);
        // Added attack time on Whirling Blades is applied before the speed multiplier.
        return std::clamp((base + (kind == Kind::Whirl ? 0.6 : 0.0)) /
            (Positive(speedMult) ? speedMult : 1.0), 0.08, 5.0);
    }

    double DirectionDegrees(Kind kind, unsigned shot, unsigned count, double spread) noexcept
    {
        if (count < 2 || shot >= count) return 0.0;
        if (kind == Kind::Whirl) return 360.0 * static_cast<double>(shot) / count;
        return Positive(spread) ? spread * (static_cast<double>(shot) / (count - 1) - 0.5) : 0.0;
    }

    unsigned DashSegments(double length, unsigned shots, double minimum) noexcept
    {
        if (!shots || !Positive(minimum) || !std::isfinite(length) || length < minimum) return 0;
        // Leave a 36-unit margin above the placement check's minimum distance,
        // so a small movement between frames cannot invalidate a free path.
        return static_cast<unsigned>(std::clamp(std::floor(length / (minimum + 36)), 1.0, std::min(10.0, double(shots))));
    }

    double DashAdvance(double length, unsigned segments, unsigned segment, double along) noexcept
    {
        if (!segments || !Positive(length) || !std::isfinite(along)) return 0.0;
        return std::clamp(length * std::min(segment, segments) / segments - along, 0.0, length);
    }

    unsigned Contacts(double oldAngle, double newAngle, double angle) noexcept
    {
        if (!(newAngle > oldAngle) || !std::isfinite(newAngle) || !std::isfinite(oldAngle) || !std::isfinite(angle)) return 0;
        const double contacts = std::floor((newAngle - angle) / 360.0) - std::floor((oldAngle - angle) / 360.0);
        return static_cast<unsigned>(std::clamp(contacts, 0.0, 4.0));
    }

    bool Walkable(double z, double start, double last) noexcept
    {
        return std::isfinite(z) && std::abs(z - start) <= 40.0 && std::abs(z - last) <= 12.0;
    }
}
