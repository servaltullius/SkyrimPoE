#include "core/BowExpansion.h"

#include "core/ProjectileStats.h"

namespace SkyrimPoE::Core
{
    std::optional<PreparedBow> ReadPreparedBow(const DataPack& pack, const GemInstance& item,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        if (pack.Generation() != 1 || !item.level || item.level > kMaxGemLevel) return {};
        const auto* def = pack.FindGem(item.gemId, 1, quality);
        const auto* set = def ? def->FindStatSet(1) : nullptr;
        if (!set) return {};
        const auto level = def->CalculationLevel(item.level, bonuses);
        if (!set->GetLevel(level)) return {};
        const auto primary = [&](const char* key) { return set->GetEffectiveStat(level, key); };
        PreparedBow out;
        out.duration = primary("base_osm_duration") / 1000.0;
        if (!(out.duration > 0)) return {};
        if (item.gemId == "gem.Barrage") {
            out.attacks = 1;
            out.repeats = static_cast<unsigned>(std::clamp(primary("empower_barrage_base_number_of_barrage_repeats"), 0.0, 16.0));
            out.perFrenzy = static_cast<unsigned>(std::clamp(primary("empower_barrage_number_of_barrage_repeats_per_frenzy_charge"), 0.0, 16.0));
            out.repeatMult = 1.0 - primary("empower_barrage_damage_-%_final_with_repeated_projectiles") / 100.0;
            out.cooldownRatio = primary("empower_barrage_cooldown_%_of_attack_time") / 100.0;
            out.maxCooldown = primary("empowered_barrage_maximum_cooldown_ms") / 1000.0;
            if (!out.repeats || !out.perFrenzy || !(out.repeatMult > 0 && out.cooldownRatio > 0 && out.maxCooldown > 0)) return {};
        } else if (item.gemId == "gem.IceTippedArrows") {
            const auto* effect = def->FindAdditionalEffect("IceTippedArrowsIceFragmentPlayer");
            const auto* shards = effect ? effect->FindStatSet(1) : nullptr;
            const auto* row = effect ? effect->GetLevel(level) : nullptr;
            if (!shards || !row) return {};
            const auto stat = [&](const char* key) { return shards->GetEffectiveStat(level, key); };
            out.attacks = static_cast<unsigned>(std::clamp(primary("shearing_bolts_number_of_empowered_attacks"), 0.0, 16.0));
            out.convert = primary("shearing_bolts_non_skill_base_physical_damage_%_to_convert_to_cold") / 100.0;
            out.fragments = static_cast<unsigned>(std::clamp(stat("base_number_of_projectiles"), 0.0, 16.0));
            out.damage = row->baseMultiplier;
            out.radius = stat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
            out.minRange = stat("skill_fragment_min_firing_distance") * kPoe2ToSkyrimDistanceScale;
            out.maxRange = stat("skill_fragment_max_firing_distance") * kPoe2ToSkyrimDistanceScale;
            out.detonation = stat("base_skill_detonation_time") / 1000.0;
            out.triggerCooldown = row->cooldown;
            if (!out.attacks || !out.fragments || out.convert != 1 || !(out.damage > 0 && out.radius > 0 &&
                out.detonation > 0 && out.maxRange >= out.minRange && out.triggerCooldown > 0) ||
                stat("active_skill_base_physical_damage_%_to_convert_to_cold") != 100) return {};
        } else return {};
        return out;
    }

    std::optional<MirageStats> ReadMirageStats(const DataPack& pack, const GemInstance& item,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        if (pack.Generation() != 1 || item.gemId != "gem.ProjectedMirage" || !item.level || item.level > kMaxGemLevel) return {};
        const auto* def = pack.FindGem(item.gemId, 1, quality);
        const auto* spawn = def ? def->FindAdditionalEffect("MirageArcherSpawnPlayer") : nullptr;
        const auto* support = def ? def->FindAdditionalEffect("SupportMirageArcherPlayer") : nullptr;
        if (!spawn || !support || !spawn->FindStatSet(1) || !support->FindStatSet(1)) return {};
        const auto level = def->CalculationLevel(item.level, bonuses);
        const auto* row = spawn->GetLevel(level);
        if (!row) return {};
        MirageStats result{
            spawn->FindStatSet(1)->GetEffectiveStat(level, "base_skill_effect_duration") / 1000.0,
            row->cooldown,
            1.0 + support->FindStatSet(1)->GetEffectiveStat(level, "support_lingering_mirage_damage_+%_final") / 100.0 };
        if (!(result.duration > 0 && result.cooldown > 0 && result.damageMult > 0 && result.damageMult < 1)) return {};
        return result;
    }

    void BowPreparation::Advance(double seconds) noexcept
    {
        if (!(seconds > 0)) return;
        if ((barrage.duration -= seconds) <= 0) barrage = {};
        if ((ice.duration -= seconds) <= 0) ice = {};
    }

    BowUse BowPreparation::Take(bool repeatable, bool sustained) noexcept
    {
        BowUse out;
        if (!repeatable) return out;
        if (barrage.attacks && barrage.duration > 0) {
            out.repeats = barrage.repeats;
            out.repeatMult = barrage.repeatMult;
            barrage = {};
        }
        if (!sustained && ice.attacks && ice.duration > 0) {
            out.ice = ice;
            if (!--ice.attacks) ice = {};
        }
        return out;
    }

    bool GrenadeCharges::Spend(double cooldown) noexcept
    {
        if (!Available() || !(cooldown > 0) || !std::isfinite(cooldown)) return false;
        if (!missing++) remaining = cooldown;
        interval_ = cooldown;
        return true;
    }

    void GrenadeCharges::Advance(double elapsed) noexcept
    {
        if (!missing || !(elapsed > 0)) return;
        remaining -= elapsed;
        while (missing && remaining <= 1e-9) {
            if (--missing) remaining += interval_;
            else remaining = 0;
        }
    }

    bool MirageTrigger::Step(std::uint64_t item, std::uint64_t equipped, bool sprinting, double elapsed,
        const MirageStats& stats, bool targets) noexcept
    {
        const bool changed = !item || !equipped || item != source || equipped != weapon;
        source = item;
        weapon = equipped;
        cooldown = std::max(0.0, cooldown - elapsed);
        remaining = changed ? 0 : std::max(0.0, remaining - elapsed);
        untilNext = std::max(0.0, untilNext - elapsed);
        const bool trigger = !changed && sprinting && !wasSprinting && targets && cooldown == 0 && stats.duration > 0 && stats.cooldown > 0;
        wasSprinting = sprinting;
        if (trigger) {
            remaining = stats.duration;
            cooldown = stats.cooldown;
            untilNext = 0;
        }
        return trigger;
    }

    void MirageTrigger::Wait(std::uint64_t item, std::uint64_t equipped, bool sprinting, double elapsed) noexcept
    {
        (void)Step(item, equipped, sprinting || wasSprinting, elapsed, {}, false);
    }

    std::optional<double> TornadoEntry(const std::array<float, 3>& start, const std::array<float, 3>& end,
        const std::array<float, 3>& center, double radius) noexcept
    {
        if (!(radius > 0)) return {};
        double len2{}, dot{}, distance2{};
        for (unsigned i = 0; i < 3; ++i) {
            const double delta = end[i] - start[i], to = center[i] - start[i];
            len2 += delta * delta;
            dot += to * delta;
            distance2 += to * to;
        }
        if (!(len2 > 0 && dot > 0)) return {};
        const double disc = dot * dot - len2 * (distance2 - radius * radius);
        if (!(disc >= 0)) return {};
        const double t = (dot - std::sqrt(disc)) / len2;
        if (t > 1) return {};
        return std::max(0.0, t);
    }
}
