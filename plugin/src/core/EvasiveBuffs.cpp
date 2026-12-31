#include "core/EvasiveBuffs.h"

#include "core/MetaBuffCore.h"
#include "core/PassiveConditions.h"
#include "core/Types.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        bool Positive(double value) noexcept { return value > 0.0 && std::isfinite(value); }
    }

    std::optional<EvasiveBuff> ReadEvasiveBuff(const SkillEffectDefinition& def, const GemInstance& gem,
        std::size_t slot, std::uint8_t level, std::uint8_t quality)
    {
        if (slot >= kSkillSlotCount || def.id != gem.gemId || def.isSupport ||
            (def.id != kWindDancerId && def.id != kGhostDanceId) ||
            !def.skillTypes.contains("HasReservation") || !level || level > 40 ||
            !gem.level || gem.level > kMaxGemLevel) return {};
        const auto row = def.levels.find(level);
        if (row == def.levels.end()) return {};
        const auto& lv = row->second;
        const bool wind = def.id == kWindDancerId;
        const double cap = lv.GetStat(wind ? "wind_dancer_maximum_number_of_stages" : "ghost_dance_max_stacks");
        if (!Positive(cap) || cap > 255 || std::floor(cap) != cap || !lv.GetStat("base_deal_no_damage")) return {};
        EvasiveBuff out;
        out.key = { slot, gem.instanceId, level, quality, MakeMetaEnergySignature(gem) };
        out.maxStages = static_cast<unsigned>(cap);
        out.intervalSec = lv.GetStat(wind ? "wind_dancer_stages_gained_every_x_ms" :
            "base_cooldown_modifiable_repeat_interval_ms") / 1000.0;
        if (!Positive(out.intervalSec)) return {};
        if (!wind) {
            out.esPerMinutePct = lv.GetStat(
                "skill_base_ghost_dance_grants_%_evasion_as_es_regeneration_per_minute_if_have_lost_ghost_dance_shroud_recently");
            if (!Positive(out.esPerMinutePct) ||
                !lv.GetStat("cooldown_recovery_modifiers_also_apply_to_repeat_interval")) return {};
            return out;
        }
        const auto* extra = def.FindAdditionalEffect("TriggeredWindDancerPlayer");
        if (!extra || extra->isSupport || !extra->levels.contains(level)) return {};
        const auto& gale = extra->levels.at(level);
        if (gale.GetStat("chance_to_trigger_wind_dancer_on_taken_hit_%") != 100.0 ||
            !gale.GetStat("global_knockback") || !gale.GetStat("is_area_damage") ||
            !gale.GetStat("attack_is_not_melee_override")) return {};
        out.evasionMorePct = lv.GetStat("wind_dancer_evasion_rating_+%_final_per_stage");
        out.cooldownSec = gale.cooldown;
        out.attackMultiplier = gale.baseMultiplier;
        out.radiusPoe = gale.GetStat("active_skill_base_area_of_effect_radius");
        out.damagePerStagePct = gale.GetStat("wind_dancer_damage_+%_final_per_stage");
        out.areaPerStagePct = gale.GetStat("wind_dancer_area_of_effect_+%_final_per_stage");
        out.knockbackPerStagePct = gale.GetStat("wind_dancer_knockback_+%_final_per_stage");
        if (!Positive(out.evasionMorePct) || !Positive(out.cooldownSec) || !Positive(out.attackMultiplier) ||
            !Positive(out.radiusPoe) || !Positive(out.damagePerStagePct) ||
            !Positive(out.areaPerStagePct) || !Positive(out.knockbackPerStagePct)) return {};
        return out;
    }

    double EvasiveBuff::EvasionMultiplier(unsigned stages) const noexcept
    {
        return 1.0 + std::min(stages, maxStages) * evasionMorePct / 100.0;
    }

    GaleForce EvasiveBuff::Gale(unsigned stages) const noexcept
    {
        if (!stages || stages > maxStages || !(attackMultiplier > 0.0)) return {};
        return {
            attackMultiplier * (1.0 + stages * damagePerStagePct / 100.0),
            radiusPoe * std::sqrt(1.0 + stages * areaPerStagePct / 100.0),
            1.0 + stages * knockbackPerStagePct / 100.0
        };
    }

    bool EvasiveMagicHits::First(std::uint32_t caster, std::uint32_t spell, std::uint32_t effect, Clock::time_point now)
    {
        if (!caster || !spell || !effect) return true;
        constexpr std::size_t maxGroups = 512;
        constexpr auto window = std::chrono::milliseconds(150);
        std::erase_if(groups_, [now, window](const Group& group) {
            return now < group.at || now - group.at > window;
        });
        for (auto& group : groups_) {
            if (group.caster != caster || group.spell != spell || std::ranges::contains(group.effects, effect)) continue;
            group.effects.push_back(effect);
            return false;
        }
        if (groups_.size() >= maxGroups) groups_.erase(groups_.begin());
        groups_.push_back({ caster, spell, now, { effect } });
        return true;
    }

    // 한 프레임이 여러 단계 경계를 넘더라도 마지막 단계의 회피를 앞선 시간에 소급하지 않는다.
    double EvasiveBuffState::MeanEvasionMultiplier(const EvasiveBuff& wind, double seconds) const noexcept
    {
        if (!Matches(wind) || !Positive(wind.intervalSec) || !Positive(seconds)) return 1.0;
        double mean = wind.EvasionMultiplier(stages_);
        double next = wind.intervalSec - progress_;
        for (unsigned stage = stages_; stage < wind.maxStages && next < seconds; ++stage, next += wind.intervalSec)
            mean += (seconds - next) / seconds * wind.evasionMorePct / 100.0;
        return mean;
    }

    bool EvasiveBuffState::Matches(const EvasiveBuff& buff) const noexcept
    {
        return key_ && *key_ == buff.key;
    }

    void EvasiveBuffState::Sync(const EvasiveBuff* active)
    {
        if (active ? Matches(*active) : !key_) return;
        *this = {};
        if (active) key_ = active->key;
    }

    double EvasiveBuffState::Advance(const EvasiveBuff& buff, double dt, double cooldownRecoveryIncPct) noexcept
    {
        if (!Matches(buff) || !Positive(buff.intervalSec) || !buff.maxStages ||
            !std::isfinite(dt) || dt < 0.0 || !std::isfinite(cooldownRecoveryIncPct)) return 0.0;
        const double speed = std::max(0.0, 1.0 + cooldownRecoveryIncPct / 100.0);
        cooldown_ = std::max(0.0, cooldown_ - dt * speed);
        const double rate = buff.esPerMinutePct > 0.0 ? speed : 1.0;
        if (stages_ < buff.maxStages) {
            progress_ += dt * rate;
            const double gained = std::floor(progress_ / buff.intervalSec + 1e-10);
            if (gained >= buff.maxStages - stages_) {
                stages_ = buff.maxStages;
                progress_ = 0.0;  // 최대 단계에 머문 시간은 다음 단계에 이월하지 않는다.
            } else {
                stages_ += static_cast<unsigned>(gained);
                progress_ = std::max(0.0, progress_ - gained * buff.intervalSec);
            }
        }
        nextSec_ = stages_ < buff.maxStages && rate > 0.0 ? (buff.intervalSec - progress_) / rate : 0.0;
        const double recent = std::min(dt, regenRemaining_);
        regenRemaining_ -= recent;
        return buff.esPerMinutePct * recent / 6000.0;
    }

    bool EvasiveBuffState::Consume(const EvasiveBuff& buff) noexcept
    {
        if (!Matches(buff) || !stages_ || cooldown_ > 1e-10) return false;
        if (buff.esPerMinutePct > 0.0) {
            --stages_;
            regenRemaining_ = kRecentlySeconds;
        } else {
            stages_ = 0;
            cooldown_ = buff.cooldownSec;
        }
        ++activations_;
        return true;
    }
}
