#include "core/RetinueSkills.h"

#include "core/DataPack.h"
#include "core/ColdBow.h"
#include "core/NativeBinding.h"
#include "core/SkillSystem.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace SkyrimPoE::Core::Retinue
{
    namespace
    {
        bool Valid(const Attack& a)
        {
            return a.low > 0 && a.high >= a.low && a.seconds > 0 && a.criticalPct > 0 && a.criticalBonusPct > 0;
        }

        unsigned Count(double v)
        {
            return v > 0 && v <= 255 && v == std::floor(v) ? static_cast<unsigned>(v) : 0;
        }

        Attack ReadAttack(const GemLevelData& row, bool spell)
        {
            return {
                row.GetStat(spell ? "spell_minimum_base_lightning_damage" : "minion_minimum_physical_damage"),
                row.GetStat(spell ? "spell_maximum_base_lightning_damage" : "minion_maximum_physical_damage"),
                row.GetStat(spell ? "minion_cast_time_ms" : "minion_attack_time_ms") / 1000,
                row.GetStat(spell ? "minion_spell_crit_chance_pct" : "minion_attack_crit_chance_pct"),
                row.GetStat("minion_critical_damage_bonus_pct")
            };
        }

        const GemLevelData* Extra(const SkillEffectDefinition& def, std::string_view id, std::uint8_t level)
        {
            const auto* child = def.FindAdditionalEffect(id);
            return child ? child->GetLevel(level) : nullptr;
        }
    }

    SlamSupports SlamSupports::Read(const SkillSlot& slot, const DataPack& pack, const StatSnapshot* requirements)
    {
        if (!slot.occupied || slot.gem.gemId != kPounce) return {};
        // Reuse the native Slam rules for family, readiness, requirements and support values.
        // The regular gem calculation already includes costs, damage and area supports.
        auto link = slot;
        auto& sockets = link.gem.socketedGems;
        if (sockets.size() > link.gem.socketCount) sockets.resize(link.gem.socketCount);
        link.gem.gemId = FormatAttackBindingId(NativeAttackKind::MeleeSlam);
        const auto aug = ComputeNativeAttackAugment(link, pack, 1, {}, requirements);
        return { aug.aftershockChancePct, aug.areaIncPct, aug.ancestralBoostIntervalSec,
            aug.ancestralBoostDamageMult, aug.ancestralBoostAreaIncPct };
    }

    double Slam::Radius(double base, const ComputedSkillStats& skill, bool aftershock) const noexcept
    {
        // Include the skill's increases and more modifiers before the single PoB radius rounding.
        const auto area = aftershock ? skill.AftershockAreaMod(boosted) :
            (boosted ? skill.ancestralAreaOfEffectMod : skill.areaOfEffectMod);
        return PobCalcRadius(base, area);
    }

    Slam Slam::Resolve(const SlamSupports& supports, const StatSnapshot& stats, SlamSequence::Result sequence,
        bool mace, bool rally, bool empowered, double rollPct) noexcept
    {
        Slam slam;
        // Native and gem Slams share the Fist interval and tree counters, including misses.
        slam.avatarFire = rally;
        slam.boosted = sequence.ancestral || rally;
        slam.directional = sequence.aftershocks;
        if (slam.boosted) slam.damage = supports.boostInterval > 0 ? supports.boostDamage : 1.3;
        slam.echoes = SlamAftershockCount(stats.passiveAilments, mace, supports.aftershockPct, rollPct,
            slam.boosted || empowered);
        return slam;
    }

    double Skill::RollHit(CompanionHit hit, double uniform, double critRoll, double areaDamage) const noexcept
    {
        const auto& source = hit == CompanionHit::Storm ? storm : attack;
        return source.Roll(uniform, critRoll) * (hit == CompanionHit::Basic ? 1.0 : areaDamage);
    }

    double Attack::Roll(double uniform, double critRoll) const noexcept
    {
        return std::lerp(low, high, std::clamp(uniform, 0.0, 1.0)) *
            (critRoll * 100 < criticalPct ? 1.0 + criticalBonusPct / 100 : 1.0);
    }

    MarkAction MarkTrigger::Resolve(bool hit, std::uint64_t currentSocket, bool eligible,
        double cooldown, const SkillResourceCost& cost, double mana, double life) noexcept
    {
        if (resolved) return MarkAction::None;
        resolved = true;
        if (!hit || socket != currentSocket) return MarkAction::None;
        if (!socket) return MarkAction::Predator;
        if (!eligible || cooldown != 0 || !cost.CanPayMagicka(mana) || !cost.CanPayHealth(life)) return MarkAction::None;
        return MarkAction::Socket;
    }

    void PredatorMark::ReplaceBowMark(BowMarks& marks) const
    {
        if (id) marks.Remove(id);
    }

    void PredatorMark::ReplacedBy(std::uint32_t actor) noexcept
    {
        if (Matches(actor)) *this = {};
    }

    double Skill::PounceTime(double attackRate, double attackSpeedFactor) const noexcept
    {
        if (kind != Kind::Wolf || !(attackRate > 0 && attackSpeedFactor > 0 && std::isfinite(attackSpeedFactor) && std::isfinite(attackRate)))
            return 0;
        return std::max(minimumTime, (1 / attackRate + addedTime) / attackSpeedFactor);
    }

    double Skill::MarkIncrease(unsigned enemies) const noexcept
    {
        return std::min(cap, perEnemy * enemies);
    }

    std::optional<Skill> Skill::Read(const SkillEffectDefinition& def, std::uint8_t level)
    {
        const auto* main = def.GetCalculationRow(level);
        if (!main || def.isSupport) return {};
        Skill s;
        s.radius = main->GetStat("active_skill_base_area_of_effect_radius");
        const auto* body = def.id == kPounce ? Extra(def, "WolfPounceSummonWolfPlayer", level) : main;
        if (!body || !(body->GetStat("minion_maximum_life") > 0)) return {};
        s.life = body->GetStat("minion_maximum_life");
        if (def.id == kOffering) {
            s.kind = Kind::Spike;
            s.duration = main->GetStat("base_skill_effect_duration") / 1000;
            s.speedInc = main->GetStat("pain_offering_attack_and_cast_speed_+%");
            s.damageInc = main->GetStat("pain_offering_damage_+%");
            if (!(s.radius > 0 && s.speedInc > 0 && s.damageInc > 0 && s.duration > 0 &&
                    main->GetStat("base_number_of_pain_offerings_allowed") == 1)) return {};
            return s;
        }
        s.speed = body->GetStat("minion_movement_speed");
        s.reach = body->GetStat("minion_maximum_attack_distance");
        s.attack = ReadAttack(*body, def.id == kMage);
        if (!(s.speed > 0 && s.reach > 0 && Valid(s.attack))) return {};
        if (def.id == kSwarm) {
            s.kind = Kind::Swarm;
            s.limit = Count(main->GetStat("ravenous_swarm_maximum_swarm_count"));
            s.interval = main->GetStat("base_cooldown_modifiable_repeat_interval_ms") / 1000;
            s.armourBreak = main->GetStat("apply_X_armour_break_on_hit");
            if (!s.limit || !(s.radius > 0 && s.interval > 0 && s.armourBreak > 0 && main->GetStat("global_poison_on_hit"))) return {};
        } else if (def.id == kMage) {
            const auto* cmd = Extra(def, "CommandSkeletalStormMagePlayer", level);
            if (!cmd) return {};
            s.kind = Kind::Mage;
            s.shield = s.life * (main->GetStat("minion_life_as_energy_shield_pct") +
                main->GetStat("minion_maximum_life_%_to_gain_as_maximum_energy_shield")) / 100;
            s.shockMore = main->GetStat("active_skill_shock_chance_+%_final");
            s.chains = Count(main->GetStat("number_of_chains"));
            s.chainDistance = main->GetStat("arc_chain_distance");
            s.reviveSec = main->GetStat("minion_revival_time_ms") / 1000;
            s.storm = ReadAttack(*cmd, true);
            s.stormRadius = cmd->GetStat("active_skill_base_area_of_effect_radius");
            s.stormDuration = cmd->GetStat("base_skill_effect_duration") / 1000;
            s.stormCooldown = cmd->GetStat("minion_cooldown_ms") / 1000;
            if (!Valid(s.storm) || !s.chains || !(s.reviveSec > 0 && s.shield > 0 && s.chainDistance > 0 &&
                    s.stormRadius > 0 && s.stormDuration > 0 && s.stormCooldown > 0)) return {};
        } else if (def.id == kPounce) {
            const auto* mark = Extra(def, "WolfPounceMarkPlayer", level);
            if (!mark) return {};
            s.kind = Kind::Wolf;
            s.minimumTime = main->GetStat("skill_minimum_use_time_ms") / 1000;
            s.addedTime = main->GetStat("additional_weapon_base_attack_time_ms") / 1000;
            if (!(s.minimumTime > 0 && s.addedTime > 0)) return {};
            s.markDelay = main->GetStat("wolf_pounce_mark_shockwave_delay_ms") / 1000;
            s.duration = mark->GetStat("base_skill_effect_duration") / 1000;
            s.perEnemy = mark->GetStat("skill_wolf_mark_damage_taken_+%_per_nearby_enemy");
            s.cap = mark->GetStat("skill_wolf_mark_damage_taken_+%_cap");
            s.limit = Count(body->GetStat("number_of_wolves_allowed"));
            s.extraRare = Count(body->GetStat("skill_cross_slash_triggered_summon_+_wolves_if_rare"));
            s.extraUnique = Count(body->GetStat("skill_cross_slash_triggered_summon_+_wolves_if_unique"));
            s.leapRadius = body->GetStat("wolf_leap_radius");
            s.leapDelay = body->GetStat("wolf_leap_added_time_by_distance_ms") / 1000;
            s.leapCooldown = body->GetStat("wolf_leap_cooldown_ms") / 1000;
            if (!s.limit || !(s.radius > 0 && s.duration > 0 && s.perEnemy > 0 && s.cap >= s.perEnemy &&
                    s.markDelay > 0 && s.leapRadius > 0 && s.leapDelay > 0 && s.leapCooldown > 0)) return {};
        } else return {};
        return s;
    }

    bool Health::Hit(double amount) noexcept
    {
        if (!Alive() || !(amount > 0) || !std::isfinite(amount)) return false;
        untouched = 0;
        const double absorbed = std::min(amount, shield);
        shield -= absorbed;
        life = std::max(0.0, life - (amount - absorbed));
        return true;
    }

    void Health::Recover(const Skill& skill, double dt) noexcept
    {
        if (!Alive() || skill.kind != Kind::Mage || !(dt > 0)) return;
        untouched += dt;
        if (untouched < skill.reviveSec) return;
        // The client specifies rapid healing after the delay, without a rate.
        life = std::min(skill.life, life + skill.life * dt);
        shield = std::min(skill.shield, shield + skill.shield * dt);
    }

    bool Revivals::Waiting(std::uint64_t instance) const noexcept
    {
        return instance && std::ranges::find(pending_, instance) != pending_.end();
    }

    void Revivals::Lost(double maxSeconds, std::uint64_t instance)
    {
        if (!(maxSeconds > 0) || Waiting(instance)) return;
        if (instance) pending_.push_back(instance);
        remaining = std::min(maxSeconds, remaining + maxSeconds / ++deaths);
    }

    bool Revivals::Advance(double dt) noexcept
    {
        if (!deaths || !(dt > 0)) return false;
        remaining = std::max(0.0, remaining - dt);
        if (remaining > 0) return false;
        deaths = 0;
        pending_.clear();
        return true;
    }

    MageFormation::Offset MageFormation::Post(std::uint64_t id, unsigned index) noexcept
    {
        constexpr std::array<Offset, kCount / 2> posts{ {
            { 88, 44 }, { 88, -44 }, { 100, 0 }, { -100, 0 },
            { 0, 100 }, { 0, -100 }, { -88, 44 }, { -88, -44 },
            { 44, 88 }, { 44, -88 }, { -44, 88 }, { -44, -88 }
        } };
        // An outer row keeps the ninth legal reservation from competing for
        // an already occupied inner post. Long routes need the same checks.
        auto result = posts[index % posts.size()];
        if (index % kCount >= posts.size()) {
            result.forward *= 1.75f;
            result.side *= 1.75f;
        }
        if (id % 2 == 0) result.side = -result.side;
        return result;
    }

    bool MageFormation::Clear(float dx, float dy, float dz) noexcept
    {
        return std::isfinite(dx) && std::isfinite(dy) && std::isfinite(dz) &&
            (std::abs(dz) >= 120 || dx * dx + dy * dy >= 64 * 64);
    }

    std::optional<double> Interception(Kind kind, double along, double side, double height, double length) noexcept
    {
        if (kind == Kind::Swarm || !(along > 0 && along < length && std::abs(height) <= 90)) return {};
        const double width = kind == Kind::Wolf ? 33 : kind == Kind::Mage ? 25 : 20;
        if (!(std::abs(side) <= width)) return {};
        return along / length;
    }
}
