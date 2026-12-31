#include "core/ElementalFields.h"
#include "core/Gen1SpellDelivery.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    std::optional<ElementalField> ReadElementalField(const DataPack& pack, std::string_view id,
        std::uint8_t level, const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        if ((id != kFrostBombId && !IsFieldCurse(id)) || !level || level > kMaxGemLevel) return {};
        const auto* gem = pack.FindGem(std::string(id), 1, quality);
        const auto* row = gem ? gem->GetCalculationRow(gem->CalculationLevel(level, bonuses)) : nullptr;
        if (!row) return {};
        ElementalField out;
        out.bomb = id == kFrostBombId;
        out.radius = row->GetStat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
        out.delay = row->GetStat(out.bomb ? "base_skill_detonation_time" : "curse_delay_duration_ms") / 1000.0;
        out.duration = row->GetStat(out.bomb ? "base_secondary_skill_effect_duration" : "base_skill_effect_duration") / 1000.0;
        out.maximumLevel = row->GetStat(out.bomb ? "frost_bomb_exposure_does_not_apply_to_enemies_of_level_higher_than_X" :
            "skill_curses_cannot_apply_to_targets_above_level");
        if (out.bomb) {
            out.initialPct = row->GetStat("active_skill_all_elemental_exposure_magnitude");
            out.incrementPct = row->GetStat("active_skill_all_elemental_exposure_compounding_magnitude");
            out.capPct = row->GetStat("active_skill_all_elemental_exposure_compounding_magnitude_cap");
            out.limit = row->GetStat("base_maximum_number_of_frost_bombs");
            out.chillMorePct = row->GetStat("active_skill_chill_as_though_damage_+%_final");
            if (!(out.limit >= 1 && out.limit <= 32 && out.incrementPct > 0 && out.capPct >= out.initialPct)) return {};
        } else {
            out.chaosCurse = id == kDespairId;
            out.initialPct = -row->GetStat(out.chaosCurse ? "base_skill_buff_chaos_damage_resistance_%_to_apply" :
                "base_skill_buff_all_elements_resistance_%_to_apply") *
                (1.0 + row->GetStat("curse_effect_+%") / 100.0);
        }
        if (!(out.radius > 0 && out.delay > 0 && out.duration > 0 && out.maximumLevel >= 0 && out.initialPct > 0) ||
            !std::isfinite(out.radius + out.delay + out.duration + out.initialPct + out.incrementPct + out.capPct + out.maximumLevel)) return {};
        return out;
    }

    std::optional<ElementalField> PrepareElementalField(const DataPack& pack, const StatSnapshot& stats,
        const ComputedSkillStats& slot, const GemInstance& gem, const Gen1CastData& delivery)
    {
        if (stats.gemGeneration != 1 || !gem.instanceId || slot.gemInstanceId != gem.instanceId ||
            slot.gemId != gem.gemId || !delivery.active) return {};
        auto field = ReadElementalField(pack, gem.gemId, gem.level,
            stats.requiredAttributeSkillLevels, stats.SkillQuality(gem.quality));
        if (!field) return {};
        field->duration *= stats.skillDurationMultiplier * slot.supportDamage.durationMult;
        const auto* source = FindGen1Source(delivery, DamageSourceRole::Primary);
        if (source && source->radiusSkyrim > 0) field->radius = source->radiusSkyrim;
        else if (field->bomb) return {};
        else field->radius *= slot.areaMult;
        if (!(field->duration > 0 && field->radius > 0) || !std::isfinite(field->duration + field->radius)) return {};
        return field;
    }

    FieldPlacement PlanFieldPlacement(const ElementalField& field, std::optional<FieldOccupancy> occupancy) noexcept
    {
        constexpr std::size_t maxPending = 64;
        if (!occupancy || occupancy->pending > maxPending || occupancy->bombs > occupancy->pending)
            return FieldPlacement::Reject;
        if (field.bomb) {
            if (!(field.limit >= 1 && field.limit <= 32)) return FieldPlacement::Reject;
            if (static_cast<double>(occupancy->bombs) >= field.limit) return FieldPlacement::ReplaceBomb;
        }
        return occupancy->pending < maxPending ? FieldPlacement::Append : FieldPlacement::Reject;
    }

    FieldTimer::Step FieldTimer::Advance(const ElementalField& field, double seconds) noexcept
    {
        if (!(seconds > 0.0) || !std::isfinite(seconds) || elapsed >= field.delay) return {};
        const double before = elapsed;
        const double after = before + seconds;
        elapsed = std::min(field.delay, after);
        Step step;
        step.finish = elapsed >= field.delay;
        step.overflow = after - elapsed;
        if (field.bomb) {
            // 폭발 시각과 같은 파동은 제외한다. 큰 프레임에서도 중간 파동 수를 잃지 않는다.
            const double through = std::min(elapsed, std::nextafter(field.delay, 0.0));
            step.pulses = static_cast<unsigned>(std::clamp(
                std::floor(through / kPulseSeconds) - std::floor(before / kPulseSeconds), 0.0, 256.0));
        }
        return step;
    }

    void ElementalDebuffs::Apply(const ElementalField& field, unsigned pulses, MonsterRarity rarity, bool unique) noexcept
    {
        if (!pulses || !(field.duration > 0 && field.initialPct > 0) ||
            !std::isfinite(field.duration + field.initialPct + field.incrementPct + field.capPct)) return;
        auto& effect = field.bomb ? exposure : curse;
        double raw = field.initialPct;
        if (field.bomb) {
            const double previous = effect.remaining > 0.0 ? effect.raw + field.incrementPct : field.initialPct;
            raw = std::min(field.capPct, std::max(field.initialPct, previous) + field.incrementPct * (pulses - 1));
        } else {
            if (field.aura && !aura && curse.remaining > 0.0) return;
            chaosCurse = field.chaosCurse;
            curseLevelLimit = field.maximumLevel;
            aura = field.aura;
        }
        // KeywordPopups.Curse / Exposure. 감폭은 누적이 끝난 값에 단 한 번 적용한다.
        const double factor = RarityFactor(rarity, unique);
        effect = { raw, raw * factor, field.duration };
    }

    void ElementalDebuffs::RemoveAura() noexcept
    {
        if (!aura) return;
        curse = {};
        chaosCurse = aura = false;
        curseLevelLimit = 0;
    }

    void ElementalDebuffs::Advance(double seconds) noexcept
    {
        if (!(seconds > 0) || !std::isfinite(seconds)) return;
        for (auto* effect : { &exposure, &curse }) {
            // 신성 모독은 범위·장착·예약을 다시 확인하는 시점에만 제거된다.
            if (effect == &curse && aura) continue;
            effect->remaining -= seconds;
            if (effect->remaining <= 0.0) *effect = {};
        }
        if (!curse.remaining) {
            chaosCurse = false;
            curseLevelLimit = 0;
        }
    }

    std::optional<ElementalField> ElementalDebuffs::SpreadingCurse() const noexcept
    {
        if (aura || curse.remaining <= 0) return {};
        return ElementalField{ .duration = curse.remaining, .maximumLevel = curseLevelLimit,
            .initialPct = curse.raw, .chaosCurse = chaosCurse };
    }

    void ElementalDebuffs::AddTo(MonsterHitResistance& resistance, double oilExposure) const noexcept
    {
        if (!resistance.poe2) return;
        for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) {
            const auto reduction = std::max(exposure.reduction, oilExposure);
            resistance.resistanceReductionPct[static_cast<std::size_t>(type)] += reduction + (chaosCurse ? 0.0 : curse.reduction);
        }
        if (chaosCurse) resistance.resistanceReductionPct[static_cast<std::size_t>(DamageType::Chaos)] += curse.reduction;
    }
}
