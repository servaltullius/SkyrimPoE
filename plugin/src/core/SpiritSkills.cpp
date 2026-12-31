#include "core/SpiritSkills.h"

#include "core/DataPack.h"

namespace SkyrimPoE::Core
{
    void SpiritSkills::Revise(std::string_view id, std::uint64_t instance, const GemLevelData& row, double auraIncPct)
    {
        if (id == "gem.EternalRage") {
            ragePerSecond = row.GetStat("ceaseless_rage_base_rage_regeneration_per_minute") / 60.0;
        } else if (id == "gem.Berserk") {
            rageEffectPct = row.GetStat("skill_base_rage_effect_+%_to_apply");
            lifeLossPerMinutePerRagePct = row.GetStat("skill_base_life_loss_%_per_minute_per_rage_while_not_losing_rage_to_apply");
        } else if (id == "gem.OverwhelmingPresence") {
            const double aura = std::max(0.0, 1.0 + (auraIncPct + row.GetStat("aura_effect_+%")) / 100.0);
            stunFactor = std::max(0.01, 1.0 + row.GetStat("skill_overwhelming_pressure_aura_enemy_stun_threshold_+%_final") * aura / 100.0);
            ailmentFactor = std::max(0.01, 1.0 + row.GetStat("skill_overwhelming_pressure_aura_enemy_ailment_threshold_+%_final") * aura / 100.0);
        } else if (id == "gem.ManaRemnants") {
            remnant.instance = instance;
            remnant.mana = row.GetStat("mana_remnants_mana_gain_per_globe");
            remnant.seconds = row.GetStat("base_remnant_duration_ms") / 1000.0;
            remnant.critInterval = row.GetStat("mana_remnants_spawn_remnant_on_crit_vs_elemental_ailment_enemy_every_X_ms") / 1000.0;
            remnant.killChancePct = row.GetStat("mana_remnants_chance_to_spawn_orb_on_killing_enemy_with_elemental_ailment_%");
        } else if (id == "gem.ScavengedPlating") {
            plating.instance = instance;
            plating.maximum = static_cast<unsigned>(std::clamp(row.GetStat("scavenged_plating_maximum_stacks_display"), 0.0,
                static_cast<double>(kPlatingLimit)));
            plating.seconds = row.GetStat("base_skill_effect_duration") / 1000.0;
            plating.armourMorePerStack = row.GetStat("scavenged_plating_armour_+%_final_per_stack");
            plating.thornsMin = row.GetStat("scavenged_plating_thorns_minimum_physical_damage");
            plating.thornsMax = row.GetStat("scavenged_plating_thorns_maximum_physical_damage");
        } else if (id == "gem.Convalescence") {
            recovery.instance = instance;
            recovery.seconds = row.GetStat("base_skill_effect_duration") / 1000.0;
        }
    }

    void PlatingStacks::Advance(double seconds, const SpiritSkills::Plating& source) noexcept
    {
        if (owner_ != source.instance || !source.instance) {
            owner_ = source.instance;
            seconds_.fill(0.0);
        }
        if (seconds > 0 && std::isfinite(seconds)) {
            for (auto& left : seconds_) left = std::max(0.0, left - seconds);
        }
    }

    void PlatingStacks::Gain(const SpiritSkills::Plating& source, MonsterRarity rarity, bool unique) noexcept
    {
        Advance(0, source);
        if (!source.instance || !source.maximum || !(source.seconds > 0.0) || !std::isfinite(source.seconds)) return;
        const auto stacks = unique ? 10u : rarity == MonsterRarity::Rare ? 5u : rarity == MonsterRarity::Magic ? 2u : 1u;
        const auto limit = std::min(source.maximum, kPlatingLimit);
        for (unsigned i = 0; i < std::min(stacks, limit); ++i)
            *std::min_element(seconds_.begin(), seconds_.begin() + limit) = source.seconds;
    }

    unsigned PlatingStacks::Count() const noexcept
    {
        return static_cast<unsigned>(std::ranges::count_if(seconds_, [](double t) { return t > 0.0; }));
    }

    void SkillIntervals::Advance(double dt) noexcept
    {
        if (!(dt > 0.0) || !std::isfinite(dt)) return;
        for (std::size_t i = 0; i < size_;) {
            active_[i].seconds -= dt;
            if (active_[i].seconds <= 1e-9) active_[i] = active_[--size_];
            else ++i;
        }
    }

    double SkillIntervals::Remaining(std::uint64_t gem) const noexcept
    {
        for (std::size_t i = 0; i < size_; ++i)
            if (active_[i].gem == gem) return active_[i].seconds;
        return 0.0;
    }

    bool SkillIntervals::Begin(std::uint64_t gem, double seconds) noexcept
    {
        if (!gem || !(seconds > 0.0) || !std::isfinite(seconds) ||
            size_ == active_.size() || Remaining(gem) > 0.0) return false;
        active_[size_++] = { gem, seconds };
        return true;
    }

    bool ManaRemnantGate::OnCritical(const SpiritSkills::Remnant& rule, bool elemental) noexcept
    {
        return elemental && Begin(rule.instance, rule.critInterval);
    }

    bool ManaRemnantGate::OnKill(const SpiritSkills::Remnant& rule, bool elemental, double rollPct) noexcept
    {
        return rule.instance && elemental && rollPct >= 0.0 && rollPct < std::clamp(rule.killChancePct, 0.0, 100.0);
    }
}
