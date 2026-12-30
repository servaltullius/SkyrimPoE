#include "core/Warcries.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <cmath>

namespace SkyrimPoE::Core
{
    void WarcryEmpowerment::Apply(DamagePacket& damage, bool dealNoElemental, bool dealNoChaos) const noexcept
    {
        if (!(firePct > 0 || chaosPct > 0)) return;
        DamageRange base;
        for (const auto& part : damage.byType) {
            base.min += part.min;
            base.max += part.max;
        }
        const auto gain = [&](DamageType type, double pct) {
            if (!(pct > 0) || !std::isfinite(pct)) return;
            auto& out = damage.byType[static_cast<std::size_t>(type)];
            out.min += base.min * pct / 100.0;
            out.max += base.max * pct / 100.0;
        };
        if (!dealNoElemental) gain(DamageType::Fire, firePct);
        if (!dealNoChaos) gain(DamageType::Chaos, chaosPct);
    }

    void WarcryGainBasis::Apply(WarcryEmpowerment bonus, DamagePacket& hit, TargetAilmentHitDamage& target,
        bool noElemental, bool noChaos) const noexcept
    {
        if (!(bonus.firePct > 0 || bonus.chaosPct > 0)) return;
        const bool hasTargetBasis = target.HasModifiers() || target.projectileHitDamagePerPiercePct != 0.0;
        const auto add = [&](DamageType type, double pct, double more, double increased) {
            if (!(pct > 0.0) || !std::isfinite(pct) || !(more > 0.0)) return;
            const auto i = static_cast<std::size_t>(type);
            const double factor = pct * more / 100.0;
            if (hasTargetBasis) {
                target.basis.byType[i].min += converted.min * factor;
                target.basis.byType[i].max += converted.max * factor;
            }
            hit.byType[i].min += converted.min * factor * increased;
            hit.byType[i].max += converted.max * factor * increased;
        };
        if (!noElemental) add(DamageType::Fire, bonus.firePct, fireMore, fireIncrease);
        if (!noChaos) add(DamageType::Chaos, bonus.chaosPct, chaosMore, chaosIncrease);
    }

    void ConvertCombust(DamagePacket& damage, double fireMorePerPower, unsigned power) noexcept
    {
        auto& fire = damage.byType[static_cast<std::size_t>(DamageType::Fire)];
        auto& physical = damage.byType[static_cast<std::size_t>(DamageType::Physical)];
        const double mult = 1.0 + fireMorePerPower * power / 100.0;
        fire = { (fire.min + physical.min) * mult, (fire.max + physical.max) * mult };
        physical = {};
    }

    std::optional<WarcrySkill> ReadWarcry(const DataPack& pack, std::string_view id, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        if (!IsWarcry(id) || !level || level > kMaxGemLevel) return {};
        const auto* gem = pack.FindGem(std::string(id), 1, quality);
        if (!gem) return {};
        const auto effective = gem->CalculationLevel(level, bonuses);
        const auto* row = gem->GetCalculationRow(effective);
        if (!row) return {};
        WarcrySkill out;
        out.infernal = id == kInfernalCryId;
        out.radius = row->GetStat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
        out.duration = row->GetStat("base_skill_effect_duration") / 1000.0;
        out.gainPct = row->GetStat(out.infernal ? "infernal_cry_exerted_attack_all_damage_%_to_gain_as_fire_%" :
            "dark_whispers_cry_gain_all_damage_%_as_chaos");
        out.powerPerUse = row->GetStat("warcry_empowers_per_X_monster_power");
        out.powerCap = row->GetStat("warcry_empowers_per_X_monster_power_mp_cap");
        const auto positive = [](double value) { return std::isfinite(value) && value > 0; };
        if (!positive(out.radius) || !positive(out.duration) || !positive(out.gainPct) ||
            !positive(out.powerPerUse) || !positive(out.powerCap)) return {};
        if (out.infernal) {
            const auto* effect = gem->FindAdditionalEffect("InfernalCryCorpseExplosionPlayer");
            const auto* hit = effect ? effect->GetLevel(effective) : nullptr;
            if (!hit || hit->GetStat("active_skill_base_physical_damage_%_to_convert_to_fire") != 100) return {};
            out.explosionDelay = row->GetStat("infernal_cry_explosion_delay_ms") / 1000.0;
            out.explosionRadius = hit->GetStat("active_skill_base_area_of_effect_radius") * kPoe2ToSkyrimDistanceScale;
            out.explosionMultiplier = hit->baseMultiplier;
            out.fireMorePerPower = hit->GetStat("infernal_cry_explosion_fire_damage_+%_final_per_corpse_power");
            if (!positive(out.explosionDelay) || !positive(out.explosionRadius) ||
                !positive(out.explosionMultiplier) || !positive(out.fireMorePerPower)) return {};
        } else {
            out.sharePct = row->GetStat("dark_whispers_cry_share_%_damage");
            out.perTargetPct = row->GetStat("dark_whispers_cry_damage_shared_per_affected_target_+%_final");
            out.minShareModifierPct = row->GetStat("dark_whispers_cry_damage_shared_per_affected_target_+%_final_min");
            if (!positive(out.sharePct) || !positive(-out.perTargetPct) || !positive(-out.minShareModifierPct) ||
                out.minShareModifierPct < -100) return {};
        }
        return out;
    }

    unsigned WarcrySkill::EmpowerCount(unsigned power) const noexcept
    {
        if (!power || !(powerPerUse > 0 && powerCap > 0)) return 0;
        const double uses = std::min<double>(power, powerCap) / powerPerUse;
        return static_cast<unsigned>(std::clamp(uses, 1.0, static_cast<double>(power)));
    }

    double WarcrySkill::SharedFraction(std::size_t linked) const noexcept
    {
        if (linked < 2 || infernal) return 0;
        const double modifier = std::max(minShareModifierPct, perTargetPct * static_cast<double>(linked));
        return (sharePct / 100.0) * (1.0 + modifier / 100.0);
    }

    void WarcryCharges::Replace(const WarcrySkill& skill, unsigned power) noexcept
    {
        remaining = skill.EmpowerCount(power);
        gainPct = skill.gainPct;
    }

    double WarcryCharges::Take(bool eligible) noexcept
    {
        if (!remaining || !eligible) return 0.0;
        --remaining;
        return gainPct;
    }

    double LinkedLoss::Member::Due(const LinkedLoss& group) const noexcept
    {
        return std::max(0.0, group.total - exempt);
    }

    void LinkedLoss::Add(Member& source, double chaosLoss, double fraction) noexcept
    {
        const double loss = chaosLoss * fraction;
        if (!(loss > 0.0) || !std::isfinite(total + loss)) return;
        total += loss;
        source.exempt += loss;
    }
}
