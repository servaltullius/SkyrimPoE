#include "core/Gen1SpellDelivery.h"

#include "core/DamageConversion.h"

namespace SkyrimPoE::Core
{
    namespace
    {
        double FiniteOr(double value, double fallback) noexcept
        {
            return std::isfinite(value) ? value : fallback;
        }

        double Clamp01(double value) noexcept
        {
            return std::clamp(FiniteOr(value, 0.0), 0.0, 1.0);
        }

        void ScalePacket(DamagePacket& packet, double factor) noexcept
        {
            DamageTypeValues multipliers{};
            multipliers.fill(factor);
            ScaleDamagePacket(packet, multipliers);
        }
    }

    Gen1DeliveryKind Gen1DeliveryForExecution(GemForms::GemExecution execution) noexcept
    {
        switch (execution) {
        case GemForms::GemExecution::S1: return Gen1DeliveryKind::Projectile;
        case GemForms::GemExecution::S2: return Gen1DeliveryKind::InstantChain;
        case GemForms::GemExecution::S3: return Gen1DeliveryKind::Nova;
        default: return Gen1DeliveryKind::None;
        }
    }

    Gen1DeliveryKind Gen1DeliveryForContent(std::string_view contentId) noexcept
    {
        const auto* entry = GemForms::FindContent(contentId);
        return entry ? Gen1DeliveryForExecution(entry->execution) : Gen1DeliveryKind::None;
    }

    Gen1CastData BuildGen1CastData(const ComputedSkillStats& stats)
    {
        Gen1CastData data;
        if (stats.damageSources.empty()) {
            return data;
        }
        data.active = true;
        data.sources.reserve(stats.damageSources.size());

        for (const auto& src : stats.damageSources) {
            Gen1CastSource out;
            out.statSetIndex = src.statSetIndex;
            out.role = src.role;
            out.hitDamage = src.hitDamage;
            out.repeatHitDamage = stats.isSealedSkill ? src.repeatHitDamage : src.hitDamage;
            out.targetAilmentHitDamage = src.targetAilmentHitDamage;
            // 피해원 치명타: 계산 엔진의 피해원 기본 치명타가 스킬과 같은 규칙(Resolute Technique 0, 추가 기본 치명타)을
            // 따르므로 그대로 쓴다. 치명타 불가는 EffectiveCritChancePctFor가 0으로 만든다.
            out.effectiveCritChancePct = stats.EffectiveCritChancePctFor(src);
            out.isProjectile = src.isProjectile;
            out.projectileCount = src.projectileCount;
            out.numberOfProjectilesCannotBeModified = src.numberOfProjectilesCannotBeModified;
            out.chainCount = src.chainCount;
            out.alwaysPierce = src.alwaysPierce;
            out.pierceCount = src.pierceCount;
            out.isAreaDamage = src.isAreaDamage;
            out.radiusSkyrim = src.radiusSkyrim;
            out.echoedRadiusSkyrim = src.echoedRadiusSkyrim;
            out.maxRangeSkyrim = src.maxRangeSkyrim;
            out.durationMs = src.durationMs;
            out.hitFrequencyMs = src.hitFrequencyMs;
            out.ailments.chillEffectMorePct = src.chillEffectMorePct;
            out.ailments.freezeBuildupMorePct = src.freezeBuildupMorePct;
            out.ailments.shockChanceMorePct = src.shockChanceMorePct;
            out.ailments.shockEffectIncPct = src.shockEffectIncPct;
            out.ailments.poisonChancePct = stats.supportPoisonChancePct;
            out.ailments.heavyStunCharges = stats.supportHeavyStunCharges;
            out.ailments.cannotPoison = stats.dealNoChaos;
            out.ailments.neverFreezeOrChill = src.neverFreezeOrChill;
            out.globalKnockback = src.globalKnockback;
            out.knockbackMorePctAtMinDist = src.knockbackMorePctAtMinDist;
            out.knockbackMorePctAtMaxDist = src.knockbackMorePctAtMaxDist;
            out.knockbackDistanceLimitSkyrim = src.knockbackDistanceLimitSkyrim;
            out.mortarMinDistanceSkyrim = src.mortarMinDistanceSkyrim;
            out.mortarMaxDistanceSkyrim = src.mortarMaxDistanceSkyrim;
            out.randomProjectileDirection = src.randomProjectileDirection;
            data.sources.push_back(std::move(out));
        }
        data.penetrationPct = stats.penetrationPct;
        data.projectileProximity = stats.projectileProximity;
        data.forkCountMax = stats.forkCountMax;
        data.afterChainDamageMult = stats.afterChainDamageMult;
        data.forkedProjectileDamageMult = stats.forkedProjectileDamageMult;
        data.supportPierceChancePct = stats.supportPierceChancePct;
        data.piercedEnemyDamageMult = stats.piercedEnemyDamageMult;
        data.echoCascades = stats.echoCascades;
        data.isSealedSkill = stats.isSealedSkill;
        data.maxSeals = stats.maxSeals;
        data.repeatsPerBrokenSeal = stats.repeatsPerBrokenSeal;
        data.sealGainIntervalSec = stats.sealGainIntervalSec;
        data.repeatUseDamageMult = stats.repeatUseDamageMult;
        return data;
    }

    const Gen1CastSource* FindGen1Source(const Gen1CastData& data, DamageSourceRole role) noexcept
    {
        const auto it = std::ranges::find(data.sources, role, &Gen1CastSource::role);
        return it == data.sources.end() ? nullptr : &*it;
    }

    double ProjectileHitDamageMultiplier(
        double forkedProjectileDamageMult, double piercedEnemyDamageMult, bool forkedProjectile, bool piercedBefore) noexcept
    {
        double mult = 1.0;
        if (forkedProjectile) {
            mult *= std::max(0.0, FiniteOr(forkedProjectileDamageMult, 1.0));
        }
        if (piercedBefore) {
            mult *= std::max(0.0, FiniteOr(piercedEnemyDamageMult, 1.0));
        }
        return mult;
    }

    double Gen1HitDamageMultiplier(const Gen1CastData& data, bool forkedProjectile) noexcept
    {
        return ProjectileHitDamageMultiplier(
            data.forkedProjectileDamageMult, data.piercedEnemyDamageMult, forkedProjectile, data.piercedEnemies != 0);
    }

    Gen1PierceBudget MakeGen1PierceBudget(
        const Gen1CastSource& primary, double supportPierceChancePct, double castPierceChancePct) noexcept
    {
        Gen1PierceBudget budget;
        budget.alwaysPierce = primary.alwaysPierce;
        if (budget.alwaysPierce) {
            return budget;
        }
        const double support = std::max(0.0, FiniteOr(supportPierceChancePct, 0.0));
        const auto roundedSupport = static_cast<std::int64_t>(std::llround(support / 100.0));
        const auto wholeSupport = static_cast<std::int64_t>(std::floor(support / 100.0));
        const std::int64_t basePierces = std::max<std::int64_t>(0, static_cast<std::int64_t>(primary.pierceCount) - roundedSupport);
        budget.guaranteed = static_cast<std::uint8_t>(std::clamp<std::int64_t>(basePierces + wholeSupport, 0, 100));
        budget.oneTimeChancePct = support - static_cast<double>(wholeSupport) * 100.0;
        budget.perHitChancePct = std::max(0.0, FiniteOr(castPierceChancePct, 0.0) - support);
        return budget;
    }

    Gen1MortarLanding Gen1MortarLandingFor(double minDistanceSkyrim, double maxDistanceSkyrim,
        double angleRoll01, double distanceRoll01, double gravityUnitsPerSec2) noexcept
    {
        double lo = std::max(0.0, FiniteOr(minDistanceSkyrim, 0.0));
        double hi = std::max(0.0, FiniteOr(maxDistanceSkyrim, 0.0));
        if (hi < lo) {
            std::swap(lo, hi);
        }
        Gen1MortarLanding landing;
        landing.distance = lo + (hi - lo) * Clamp01(distanceRoll01);
        const double angle = Clamp01(angleRoll01) * 2.0 * std::numbers::pi;
        landing.offsetX = std::cos(angle) * landing.distance;
        landing.offsetY = std::sin(angle) * landing.distance;
        // 45° 포물선: 사거리 R = v²/g, 비행 시간 t = 2·v·sin45°/g = √2·v/g(같은 높이에 떨어진다고 봄).
        const double g = std::max(0.0, FiniteOr(gravityUnitsPerSec2, 0.0));
        if (g <= 1e-6) {
            landing.flightSec = kGen1MortarMaxFlightSec;
            return landing;
        }
        landing.launchSpeed = std::sqrt(landing.distance * g);
        landing.flightSec = std::clamp(std::numbers::sqrt2 * landing.launchSpeed / g,
            kGen1MortarMinFlightSec, kGen1MortarMaxFlightSec);
        return landing;
    }

    Gen1PulseStep AdvanceGen1Pulse(double accumulatedMs, double deltaMs, std::uint32_t frequencyMs,
        std::uint32_t maxPulses) noexcept
    {
        Gen1PulseStep step;
        if (frequencyMs == 0) {
            return step;
        }
        const double freq = static_cast<double>(frequencyMs);
        const double total = std::max(0.0, FiniteOr(accumulatedMs, 0.0)) + std::max(0.0, FiniteOr(deltaMs, 0.0));
        const double due = std::floor(total / freq);
        if (due > static_cast<double>(maxPulses)) {
            // 상한에 걸려 밀린 적중은 버린다(다음 갱신에 몰아 주지 않음).
            step.pulses = maxPulses;
            step.remainderMs = 0.0;
            return step;
        }
        step.pulses = static_cast<std::uint32_t>(due);
        step.remainderMs = total - due * freq;
        return step;
    }

    void Gen1SealState::Advance(double deltaSec, double intervalSec, std::uint8_t maxSeals) noexcept
    {
        if (seals_ > maxSeals) {
            seals_ = maxSeals;
        }
        if (maxSeals == 0 || !std::isfinite(intervalSec) || intervalSec <= 0.0 ||
            !std::isfinite(deltaSec) || deltaSec <= 0.0) {
            return;
        }
        if (seals_ >= maxSeals) {
            progressSec_ = 0.0;
            return;
        }
        progressSec_ += deltaSec;
        while (progressSec_ >= intervalSec && seals_ < maxSeals) {
            progressSec_ -= intervalSec;
            ++seals_;
        }
        if (seals_ >= maxSeals) {
            progressSec_ = 0.0;
        }
    }

    std::uint8_t Gen1SealState::BreakAll() noexcept
    {
        const auto broken = seals_;
        seals_ = 0;
        progressSec_ = 0.0;
        return broken;
    }

    std::uint32_t Gen1SealRepeatCount(std::uint8_t brokenSeals, std::uint8_t repeatsPerBrokenSeal) noexcept
    {
        return static_cast<std::uint32_t>(brokenSeals) * static_cast<std::uint32_t>(repeatsPerBrokenSeal);
    }

    std::vector<Gen1RepeatStep> PlanGen1Repeats(std::uint8_t echoCascades, std::uint32_t sealRepeats, double intervalSec)
    {
        const double step = (std::isfinite(intervalSec) && intervalSec > 0.0) ? intervalSec : kGen1RepeatIntervalSec;
        std::vector<Gen1RepeatStep> plan;
        plan.reserve(static_cast<std::size_t>(echoCascades) + sealRepeats);
        for (std::uint8_t i = 0; i < echoCascades; ++i) {
            plan.push_back({ step * static_cast<double>(plan.size() + 1), Gen1RepeatKind::Echo });
        }
        for (std::uint32_t i = 0; i < sealRepeats; ++i) {
            plan.push_back({ step * static_cast<double>(plan.size() + 1), Gen1RepeatKind::Seal });
        }
        return plan;
    }

    double Gen1EchoRadius(const Gen1CastSource& source) noexcept
    {
        return source.echoedRadiusSkyrim > 0.0 ? source.echoedRadiusSkyrim : source.radiusSkyrim;
    }

    void ApplyGen1EchoRadius(Gen1CastData& data) noexcept
    {
        for (auto& src : data.sources) {
            src.radiusSkyrim = Gen1EchoRadius(src);
        }
    }

    void ApplyGen1RepeatDamage(Gen1CastData& data) noexcept
    {
        const double mult = std::max(0.0, FiniteOr(data.repeatUseDamageMult, 1.0));
        for (auto& src : data.sources) {
            src.hitDamage = src.repeatHitDamage;
            ScalePacket(src.targetAilmentHitDamage.basis, mult);
        }
    }

    void ScaleGen1Cast(Gen1CastData& data, double damageMult, double radiusMult) noexcept
    {
        const double dmg = std::max(0.0, FiniteOr(damageMult, 1.0));
        const double rad = std::max(0.0, FiniteOr(radiusMult, 1.0));
        for (auto& src : data.sources) {
            ScalePacket(src.hitDamage, dmg);
            ScalePacket(src.repeatHitDamage, dmg);
            ScalePacket(src.targetAilmentHitDamage.basis, dmg);
            src.radiusSkyrim *= rad;
            src.echoedRadiusSkyrim *= rad;
        }
    }

    double Gen1KnockbackMagnitude(const Gen1CastSource& source, double distanceSkyrim, double baseMagnitude) noexcept
    {
        if (!source.globalKnockback || !std::isfinite(baseMagnitude) || baseMagnitude <= 0.0) {
            return 0.0;
        }
        const double limit = FiniteOr(source.knockbackDistanceLimitSkyrim, 0.0);
        const double t = limit > 0.0 ? std::clamp(FiniteOr(distanceSkyrim, 0.0) / limit, 0.0, 1.0) : 0.0;
        const double morePct = FiniteOr(source.knockbackMorePctAtMinDist, 0.0) +
            (FiniteOr(source.knockbackMorePctAtMaxDist, 0.0) - FiniteOr(source.knockbackMorePctAtMinDist, 0.0)) * t;
        return std::max(0.0, baseMagnitude * (1.0 + morePct / 100.0));
    }

    Gen1ProjectilePlan MakeGen1ProjectilePlan(const Gen1CastData& data) noexcept
    {
        Gen1ProjectilePlan plan;
        for (std::size_t i = 0; i < data.sources.size(); ++i) {
            const auto& src = data.sources[i];
            int* slot = nullptr;
            switch (src.role) {
            case DamageSourceRole::Primary: slot = &plan.primary; break;
            case DamageSourceRole::OnProjectileImpact: slot = &plan.impactExplosion; break;
            case DamageSourceRole::OnTerrainCollision: slot = &plan.terrainExplosion; break;
            case DamageSourceRole::OnChilledOrFrozenHit: slot = &plan.chilledHitChunks; break;
            default: break;
            }
            if (slot && *slot < 0) {
                *slot = static_cast<int>(i);
            }
        }
        if (plan.primary < 0) {
            return plan;
        }
        const auto& primary = data.sources[static_cast<std::size_t>(plan.primary)];
        plan.pulsesInArea = primary.hitFrequencyMs > 0 && primary.isAreaDamage && primary.radiusSkyrim > 0.0;
        plan.passesThroughEnemies = plan.pulsesInArea || primary.alwaysPierce;
        plan.lifetimeSec = static_cast<double>(primary.durationMs) / 1000.0;
        plan.maxRangeSkyrim = std::max(0.0, primary.maxRangeSkyrim);
        plan.explodesAtEnd = plan.impactExplosion >= 0;
        return plan;
    }
}
