#include "core/RallySkills.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        unsigned Count(double value) noexcept
        {
            return value > 0 && value <= 255 && std::floor(value) == value ? static_cast<unsigned>(value) : 0;
        }
        template<class... T> bool Positive(T... values)
        {
            return ((values > 0 && std::isfinite(values)) && ...);
        }
    }

    std::optional<RallySkill> RallySkill::Read(const SkillEffectDefinition& gem, std::uint8_t level)
    {
        const bool ancestral = gem.id == kAncestralCryId;
        if ((!ancestral && gem.id != kIntimidateId) || !level || !gem.GetCalculationRow(level)) return {};
        const auto* main = gem.FindStatSet(1);
        const auto* effect = gem.FindAdditionalEffect(ancestral ?
            "AncestralCryShockwavePlayer" : "TriggeredIntimidateShockwavePlayer");
        const auto* wave = effect ? effect->GetLevel(level) : nullptr;
        if (!main || !main->GetLevel(level) || !wave) return {};
        const auto stat = [&](const char* key) { return main->GetEffectiveStat(level, key); };
        RallySkill out{};
        out.cry.radius = stat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
        out.cry.duration = stat(ancestral ? "base_skill_effect_duration" : "warcry_intimidate_for_ms") / 1000;
        out.waveAttack = wave->baseMultiplier;
        out.waveRadius = wave->GetStat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
        if (!Positive(out.cry.radius, out.cry.duration, out.waveAttack, out.waveRadius)) return {};
        if (!ancestral) {
            out.cry.powerPerUse = stat("warcry_empowers_per_X_monster_power");
            out.cry.powerCap = stat("warcry_empowers_per_X_monster_power_mp_cap");
            out.limit = Count(stat("insulting_cry_max_triggered_shockwaves_per_action"));
            out.waveStunMore = wave->GetStat("active_skill_hit_damage_stun_multiplier_+%_final");
            if (!Positive(out.cry.powerPerUse, out.cry.powerCap, out.limit, out.waveStunMore)) return {};
            return out;
        }
        const auto* mortar = gem.FindAdditionalEffect("AncestralCryProjectilePlayer");
        const auto* hit = mortar ? mortar->GetLevel(level) : nullptr;
        constexpr auto conversion = "active_skill_base_physical_damage_%_to_convert_to_fire";
        if (!hit || hit->GetStat(conversion) != 100 || wave->GetStat(conversion) != 100 ||
            stat("ancestral_cry_non_skill_physical_to_fire_convert_%") != 100) return {};
        out.glory = stat("active_skill_requires_X_glory");
        out.gloryPerPower = stat("active_skill_generates_mp_%_glory_per_ignite") / 100;
        out.additionalStrikes = Count(stat("ancestral_cry_empowered_attacks_strike_X_additional_enemies"));
        out.durationPerEndurance = stat("ancestral_cry_duration_+%_final_per_removable_endurance_charge");
        out.waveStep = stat("ancestral_cry_triggers_shockwave_every_X_units_travelled") * kPoe2ToSkyrimDistanceScale;
        out.waveOffset = wave->GetStat("cascade_aftershock_additional_offset_distance") * kPoe2ToSkyrimDistanceScale;
        out.mortarCooldown = hit->cooldown;
        out.mortarAttack = hit->baseMultiplier;
        out.mortarRadius = hit->GetStat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
        out.minimum = hit->GetStat("skill_mortar_minimum_projectile_distance") * kPoe2ToSkyrimDistanceScale;
        out.maximum = hit->GetStat("skill_mortar_maximum_projectile_distance") * kPoe2ToSkyrimDistanceScale;
        out.projectiles = Count(hit->GetStat("base_number_of_projectiles"));
        if (!Positive(out.glory, out.gloryPerPower, out.durationPerEndurance, out.waveStep, out.waveOffset,
                out.mortarCooldown, out.mortarAttack, out.mortarRadius, out.projectiles, out.additionalStrikes,
                out.minimum, out.maximum - out.minimum)) return {};
        return out;
    }

    double RallySkill::Duration(unsigned endurance) const noexcept
    {
        return cry.duration * (1 + durationPerEndurance * endurance / 100);
    }

    RallyAction::Triggers RallyAction::Hit(bool strike, bool cooled) noexcept
    {
        Triggers result{ waves != 0, strike && cooled && eruption };
        if (result.shockwave) --waves;
        if (result.mortar) eruption = false;
        return result;
    }

    RallySteps::Crossing RallySteps::Advance(double distance, double step) noexcept
    {
        if (!Positive(step) || !std::isfinite(distance) || distance < 0 || distance > 8 * step) {
            remainder = 0;
            return {};
        }
        const double first = step - remainder;
        remainder += distance;
        const auto count = static_cast<unsigned>(std::floor(remainder / step));
        remainder -= step * count;
        return { count, first };
    }
}
