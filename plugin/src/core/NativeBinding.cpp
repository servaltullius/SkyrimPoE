#include "core/NativeBinding.h"
#include "core/EquipmentPassives.h"
#include "core/PopularSupports.h"

#include "core/Gen1SpellDelivery.h"
#include "core/DamageConversion.h"
#include "core/GemForms.h"
#include "core/RulesPack.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <format>

namespace SkyrimPoE::Core
{
    namespace
    {
        // 원본 주문과 활에 공통인 재발사 예산 상한.
        constexpr std::int32_t kMaxChainCount = 12;
    }

    unsigned SlamAftershockCount(const PassiveStatTotals& passives, bool mace,
        double supportChancePct, double rollPct, bool empowered) noexcept
    {
        const double total = supportChancePct + passives.aftershockChancePct +
            (empowered && passives.choiceRules ? passives.empoweredSlamAftershockChancePct : 0.0) +
            (mace ? passives.maceAftershockChancePct : 0.0);
        if (!std::isfinite(total) || total <= 0.0) return 0;
        // Bound the pending AoE queue even for malformed input. All current sources together give < 200%.
        constexpr unsigned maxAftershocks = 4;
        if (total >= maxAftershocks * 100.0) return maxAftershocks;
        const auto guaranteed = static_cast<unsigned>(total / 100.0);
        return guaranteed + (rollPct < total - guaranteed * 100.0 ? 1u : 0u);
    }

    bool IsNativeSpellId(std::string_view gemId) noexcept
    {
        return gemId.starts_with(kNativeSpellPrefix) && gemId.size() > kNativeSpellPrefix.size();
    }

    bool IsNativeBindingId(std::string_view gemId) noexcept
    {
        return IsNativeSpellId(gemId) || IsNativeAttackId(gemId);
    }

    bool IsNativeAttackId(std::string_view gemId) noexcept
    {
        return ParseAttackBindingId(gemId).has_value();
    }

    std::optional<NativeAttackKind> ParseAttackBindingId(std::string_view bindingId) noexcept
    {
        for (const auto kind : { NativeAttackKind::MeleeStrike, NativeAttackKind::MeleeSlam, NativeAttackKind::BowShot }) {
            if (bindingId == FormatAttackBindingId(kind)) {
                return kind;
            }
        }
        return std::nullopt;
    }

    std::string_view FormatAttackBindingId(NativeAttackKind kind) noexcept
    {
        switch (kind) {
        case NativeAttackKind::MeleeStrike: return "attack:MeleeStrike";
        case NativeAttackKind::MeleeSlam: return "attack:MeleeSlam";
        case NativeAttackKind::BowShot: return "attack:Bow";
        }
        return {};
    }

    std::unordered_set<std::string> InferNativeAttackSkillTypes(NativeAttackKind kind)
    {
        switch (kind) {
        case NativeAttackKind::MeleeStrike: return { "Attack", "Melee", "MeleeSingleTarget" };
        case NativeAttackKind::MeleeSlam: return { "Attack", "Melee", "Slam", "Area" };
        case NativeAttackKind::BowShot: return { "Attack", "RangedAttack", "Projectile", "Bow" };
        }
        return {};
    }

    NativeAttackAugmentStats ComputeNativeAttackAugment(
        const SkillSlot& slot, const DataPack& pack, std::uint32_t generation,
        const GemReadyCheck& readyOverride, const StatSnapshot* requirements, bool usedByClone)
    {
        NativeAttackAugmentStats out;
        if (!slot.occupied || generation != 1) {
            return out;
        }
        const auto kind = ParseAttackBindingId(slot.gem.gemId);
        const auto* content = GemForms::FindContent(slot.gem.gemId);
        const bool bowGem = content && content->execution == GemForms::GemExecution::S7;
        const auto* root = bowGem ? pack.FindGem(slot.gem.gemId, generation) : nullptr;
        if (!kind && !root) {
            return out;
        }
        const bool bow = bowGem || kind == NativeAttackKind::BowShot;
        // ParseGen1Gems admits the development catalog as a whole. The 0.5
        // melee path did not filter by attributes or enlarge aftershocks.
        const bool devMelee = !bow && pack.FindGem("sup.MagnifiedArea2", generation);
        const auto baseTypes = root ? root->skillTypes : InferNativeAttackSkillTypes(*kind);
        std::unordered_set<std::string> extraTypes;
        if (kind) extraTypes.insert("Hit");
        if (bowGem && usedByClone) extraTypes.insert("UsedByClone");
        std::unordered_set<std::string> seenFamilies;
        double areaIncPct = 0.0;
        double areaMore = 1.0;
        double piercePct = 0.0;
        std::int32_t flatPierce = 0;

        for (std::size_t i = 0; i < slot.gem.socketedGems.size(); ++i) {
            const auto& child = slot.gem.socketedGems[i];
            auto& row = out.supportRows.emplace_back(NativeSupportEvalRow{ i, child.gemId });
            const auto* def = pack.FindGem(child.gemId, generation);
            if (!def || !def->isSupport) {
                row.reason = "알 수 없는 보조 젬";
                continue;
            }
            const auto use = GemForms::ClassifyUseWithReady(generation, child.gemId,
                [&](std::string_view id, bool ready) { return readyOverride ? readyOverride(id) : ready; });
            if (!use.socket) {
                row.reason = GemForms::UseReasonText(use.reason);
                continue;
            }
            const auto levelIt = def->levels.find(child.level);
            if (levelIt == def->levels.end()) {
                row.reason = "레벨 데이터 없음";
                continue;
            }
            const auto* level = &levelIt->second;
            if ((bow || devMelee) && requirements && !MeetsGemRequirements(*level, *requirements)) {
                row.reason = "요구치 미달";
                continue;
            }
            if (!(root ? pack.CanSupportApply(def->id, root->id, &extraTypes, generation) :
                    pack.CanSupportApplyToTypes(def->id, baseTypes, &extraTypes, generation))) {
                row.reason = "이 공격과 호환되지 않는 보조 젬";
                continue;
            }
            const auto& family = def->gemFamily.empty() ? def->id : def->gemFamily;
            if (!seenFamilies.insert(family).second) {
                row.reason = "같은 계열 보조 중복";
                continue;
            }

            if (const auto reason = NativeAttackSupportBlock(slot.gem.gemId, def->id); !reason.empty()) {
                row.reason = reason;
                continue;
            }
            const bool unifiedPenetration = level->GetStat("base_penetrate_elemental_resistances_%") > 0;
            if (unifiedPenetration) {
                out.elementalPenetration = true;
                const auto pen = SummarizeGen1SupportEffect(*level).penetrationPct;
                for (std::size_t type = 0; type < pen.size(); ++type) out.penetrationPct[type] += pen[type];
            }
            if (devMelee && kind == NativeAttackKind::MeleeSlam) {
                areaIncPct += level->GetStat("base_skill_area_of_effect_+%");
            }
            if (bow) {
                const auto effect = SummarizeGen1SupportEffect(*level);
                if (!bowGem && (effect.critChanceMult != 1.0 || effect.critDamageBonusMult != 1.0)) {
                    row.reason = "적용 안 됨 · 원본 활은 스카이림 무기의 치명 판정을 사용합니다.";
                    continue;
                }
                bool applicablePenetration = unifiedPenetration;
                for (const auto& [element, type] : { std::pair{ "Fire", DamageType::Fire },
                         std::pair{ "Cold", DamageType::Cold }, std::pair{ "Lightning", DamageType::Lightning } }) {
                    const auto index = static_cast<std::size_t>(type);
                    if (!unifiedPenetration && effect.penetrationPct[index] != 0.0 && baseTypes.contains(element)) {
                        out.penetrationPct[index] += effect.penetrationPct[index];
                        applicablePenetration = true;
                    }
                }
                if (!applicablePenetration && std::ranges::any_of(effect.penetrationPct,
                        [](double penetration) { return penetration != 0.0; })) {
                    row.reason = "적용 안 됨 · 이 화살에 해당 원소의 효과 피해가 없습니다.";
                    continue;
                }
                out.hitDamageMult *= effect.hitDamageMult * effect.damageMult;
                out.attackSpeedMult *= effect.skillSpeedMult;
                out.critChanceMult *= effect.critChanceMult;
                out.critBonusMult *= effect.critDamageBonusMult;
                out.areaDamageMult *= effect.areaDamageMult;
                areaIncPct += effect.areaOfEffectIncPct;
                areaMore *= effect.areaOfEffectMult;
                out.additionalProjectiles = static_cast<std::uint8_t>(std::clamp(
                    out.additionalProjectiles + effect.additionalProjectiles, 0, kMaxAdditionalProjectiles));
                out.chainCount = static_cast<std::uint8_t>(std::clamp(
                    out.chainCount + effect.additionalChains, 0, kMaxChainCount));
                out.forkEnabled |= effect.projectilesFork;
                out.forkedDamageMult *= effect.forkedProjectileDamageMult;
                out.afterChainDamageMult *= effect.afterChainDamageMult;
                piercePct += effect.pierceChancePct;
                flatPierce += static_cast<std::int32_t>(std::llround(level->GetStat("projectile_base_number_of_targets_to_pierce")));
                out.piercedEnemyDamageMult *= effect.piercedEnemyDamageMult;
            }
            row.applied = true;
            extraTypes.insert(def->addSkillTypes.begin(), def->addSkillTypes.end());
            out.supportDamage.Include(*level);
            out.physicalDamageMult *= 1.0 + level->GetStat("support_brutality_physical_damage_+%_final") / 100.0;
            out.physicalDamageMult *= 1.0 + level->GetStat("support_melee_physical_damage_+%_final") / 100.0;
            out.attackSpeedMult *= 1.0 + level->GetStat("support_melee_physical_damage_attack_speed_+%_final") / 100.0;
            if (level->costMultiplier > 0.0 && std::isfinite(level->costMultiplier)) {
                // S7 passes finalCostFactor to ComputePoe2SkillCosts after the ordinary
                // support cost multiplier. Only native melee settles the combined factor.
                out.costMult *= bow ? level->costMultiplier : SupportCostFactor(*level);
            }
            out.dealNoElemental |= level->GetStat("deal_no_elemental_damage") != 0.0;
            out.dealNoChaos |= level->GetStat("base_deal_no_chaos_damage") != 0.0;
            out.poisonChancePct += level->GetStat("base_chance_to_poison_on_hit_%");
            out.heavyStunCharges += SummarizeGen1SupportEffect(*level).heavyStunCharges;

            if (kind == NativeAttackKind::MeleeSlam) {
                out.aftershockChancePct += level->GetStat("slam_aftershock_chance_%");
                if (const double intervalMs = level->GetStat("ancestral_slam_interval_duration"); intervalMs > 0.0) {
                    out.ancestralBoostIntervalSec = intervalMs / 1000.0;
                    // PoB 0.23.1 Modules/CalcSetup.lua:731-732: Slam 조상 강화.
                    out.ancestralBoostDamageMult = 1.3;
                    out.ancestralBoostAreaIncPct = 25.0;
                }
            }
        }
        out.attackSpeedMult *= std::max(0.1, 1.0 + out.supportDamage.attackSpeedIncPct / 100.0);
        out.areaMult = std::sqrt(std::max(0.0, (1.0 + areaIncPct / 100.0) * areaMore));
        out.areaIncPct = areaIncPct;
        out.areaMoreMult = areaMore;
        const auto wholePierces = static_cast<std::int32_t>(std::floor(piercePct / 100.0));
        out.pierceCount = static_cast<std::uint8_t>(std::clamp(flatPierce + wholePierces, 0, kMaxPierceCount));
        out.pierceChancePct = std::clamp(piercePct - wholePierces * 100.0, 0.0, 100.0);
        return out;
    }

    static void IncludeLinkedColours(SupportDamage& damage, const SkillSlot& slot,
        const DataPack& pack, const StatSnapshot& snap) noexcept
    {
        const auto& p = snap.passiveAilments;
        if (!p.choiceRules || !snap.poe2Passives) return;
        const auto& colours = p.equipment;
        if (!(colours.damagePerRedPct || colours.speedPerGreenPct || colours.critPerBluePct)) return;
        const auto counts = CountSupportColours(slot, pack);
        damage.linkedDamageIncPct = counts.red * colours.damagePerRedPct;
        damage.linkedSpeedIncPct = counts.green * colours.speedPerGreenPct;
        damage.linkedCritIncPct = counts.blue * colours.critPerBluePct;
    }

    void ApplyLinkedAttackBonuses(NativeAttackAugmentStats& aug, const SkillSlot& slot,
        const DataPack& pack, const StatSnapshot& snap, bool melee, bool offHand) noexcept
    {
        IncludeLinkedColours(aug.supportDamage, slot, pack, snap);
        // NativeAttackFactor already applies ordinary increases. Add the local
        // speed to that same sum instead of multiplying the two increases.
        const double localSpeed = aug.supportDamage.attackSpeedIncPct;
        // Gem skills already fold Rage into localSpeed in StatEngine. Native
        // melee augments have not seen a rage snapshot until this point.
        const auto rageSpeed = melee && IsNativeAttackId(slot.gem.gemId) && snap.rage < snap.rageParameters.maximum ?
            aug.supportDamage.attackSpeedBelowMaxRagePct : 0.0;
        if (const double extra = aug.supportDamage.linkedSpeedIncPct + localSpeed + rageSpeed; extra != 0.0) {
            const auto& bonuses = snap.NativeHits(offHand);
            const auto sum = bonuses.attackSpeedIncPct + (melee ? bonuses.meleeSpeedIncPct : 0.0);
            aug.attackSpeedMult *= std::max(0.1, 1.0 + (sum + extra) / 100.0) /
                (bonuses.AttackSpeedFactor(melee) * std::max(0.1, 1.0 + localSpeed / 100.0));
        }
    }

    std::string FormatSpellBindingId(std::string_view pluginName, std::uint32_t localFormId)
    {
        if (pluginName.empty() || localFormId == 0) {
            return {};
        }
        return std::format("{}{}|{:06X}", kNativeSpellPrefix, pluginName, localFormId & 0x00FFFFFFu);
    }

    std::optional<ParsedSpellKey> ParseSpellBindingId(std::string_view bindingId)
    {
        if (!IsNativeSpellId(bindingId)) {
            return std::nullopt;
        }
        const auto rest = bindingId.substr(kNativeSpellPrefix.size());
        const auto bar = rest.rfind('|');
        if (bar == std::string_view::npos || bar == 0 || bar + 1 >= rest.size()) {
            return std::nullopt;
        }
        const auto plugin = rest.substr(0, bar);
        const auto hexStr = rest.substr(bar + 1);
        if (hexStr.size() > 6) {
            return std::nullopt;
        }
        std::uint32_t localId = 0;
        const auto [ptr, ec] = std::from_chars(hexStr.data(), hexStr.data() + hexStr.size(), localId, 16);
        if (ec != std::errc{} || ptr != hexStr.data() + hexStr.size() || localId == 0 || localId > 0x00FFFFFFu) {
            return std::nullopt;
        }
        return ParsedSpellKey{ std::string(plugin), localId };
    }

    NativeMetaDelivery ClassifyNativeMetaDelivery(const NativeSpellDescriptor& desc) noexcept
    {
        // 망토는 즉시 시전의 효과 값 전달이 엇갈려(F1) 확인 전까지 막는다(결정 305).
        if (desc.hasCloak) {
            return NativeMetaDelivery::Unverified;
        }
        if (desc.delivery == NativeDelivery::Aimed &&
            (desc.projectileKind == NativeProjectileKind::Missile || desc.projectileKind == NativeProjectileKind::Beam)) {
            return NativeMetaDelivery::AimedProjectile;
        }
        if (desc.delivery == NativeDelivery::Self) {
            return NativeMetaDelivery::SelfCast;
        }
        return NativeMetaDelivery::Unverified;
    }

    bool NativeShotCarriesPower(const NativeSpellDescriptor& desc) noexcept
    {
        // 망토·위험 지대는 피해를 파생 주문이 주므로 투사체 세기가 닿지 않는다.
        if (!desc.powerAffectsMagnitude || desc.hasCloak || desc.hasHazard) {
            return false;
        }
        if (desc.delivery != NativeDelivery::Aimed && desc.delivery != NativeDelivery::TargetLocation) {
            return false;
        }
        switch (desc.projectileKind) {
        case NativeProjectileKind::Missile:
        case NativeProjectileKind::Lobber:
        case NativeProjectileKind::Beam:
            return true;
        default:
            return false;
        }
    }

    std::unordered_set<std::string> InferNativeSpellSkillTypes(const NativeSpellDescriptor& desc)
    {
        std::unordered_set<std::string> types;
        types.insert("Spell");
        if (desc.hasDamage) {
            types.insert("Damage");
        }
        if (desc.isProjectile) {
            types.insert("Projectile");
            types.insert("ProjectileNumber");
        }
        if (desc.isArea) {
            types.insert("Area");
        }
        if (desc.isRepeatable) {
            types.insert("Triggerable");
            types.insert("Cascadable");
            types.insert("Unleashable");
        } else {
            types.insert("Channel");
        }
        if (desc.isFire) {
            types.insert("Fire");
        }
        if (desc.isCold) {
            types.insert("Cold");
        }
        if (desc.isLightning) {
            types.insert("Lightning");
        }
        return types;
    }

    NativeSpellAugmentStats ComputeNativeSpellAugment(
        const SkillSlot& slot,
        const NativeSpellDescriptor& desc,
        const DataPack& pack,
        const StatSnapshot* snap,
        bool enforceRequirements,
        std::uint32_t generation,
        NativeSpellPayment payment)
    {
        NativeSpellAugmentStats out;
        if (!slot.occupied || !IsNativeSpellId(slot.gem.gemId)) {
            return out;
        }
        out.valid = true;
        out.slotIndex = slot.slotIndex;
        out.bindingId = slot.gem.gemId;

        const auto baseTypes = InferNativeSpellSkillTypes(desc);
        std::unordered_set<std::string> extraTypes;
        std::unordered_set<std::string> seenFamilies;

        double dmgMore = 1.0;
        double areaDmgMore = 1.0;
        double areaMore = 1.0;
        double incAreaPct = 0.0;
        double castSpeedIncPct = 0.0;
        double castSpeedMore = 1.0;
        double critChanceMore = 1.0;
        double critBonusMore = 1.0;
        double manaMult = 1.0;
        double withoutEfficiency = 1.0;
        double pierceChanceSum = 0.0;
        std::int32_t flatPierce = 0;
        std::int32_t addProj = 0;
        std::int32_t addChains = 0;
        std::int32_t echoCascades = 0;
        double echoedAreaIncPct = 0.0;
        std::int32_t maxSeals = 0;
        double sealIntervalPct = 0.0;
        std::int32_t repeatsPerSeal = 0;
        double forkDmgMult = 1.0;
        double pierceDmgMult = 1.0;
        double repeatDmgMult = 1.0;

        for (std::size_t idx = 0; idx < slot.gem.socketedGems.size(); ++idx) {
            const auto& supInst = slot.gem.socketedGems[idx];
            NativeSupportEvalRow row{ idx, supInst.gemId, false, {} };
            const auto* supDef = pack.FindGem(supInst.gemId, generation);
            if (!supDef || !supDef->isSupport) {
                row.reason = "알 수 없는 보조 젬";
                out.supportRows.push_back(std::move(row));
                continue;
            }
            const auto useInfo = GemForms::ClassifyUse(generation, supInst.gemId);
            if (generation != 0 && !useInfo.socket) {
                row.reason = std::string(GemForms::UseReasonText(useInfo.reason));
                out.supportRows.push_back(std::move(row));
                continue;
            }
            const auto* supLv = supDef->GetLevel(supInst.level);
            if (!supLv) {
                row.reason = "레벨 데이터 없음";
                out.supportRows.push_back(std::move(row));
                continue;
            }
            if (enforceRequirements && snap && !MeetsGemRequirements(*supLv, *snap)) {
                row.reason = "요구치 미달";
                out.supportRows.push_back(std::move(row));
                continue;
            }
            if (const auto reason = NativeSpellSupportBlock(supDef->id); !reason.empty()) {
                row.reason = reason;
                out.supportRows.push_back(std::move(row));
                continue;
            }
            if (!supDef->gemFamily.empty() && !seenFamilies.insert(supDef->gemFamily).second) {
                row.reason = "같은 계열 보조 중복";
                out.supportRows.push_back(std::move(row));
                continue;
            }
            if (!pack.CanSupportApplyToTypes(supDef->id, baseTypes, extraTypes.empty() ? nullptr : &extraTypes, generation)) {
                row.reason = "이 주문에 적용 불가";
                out.supportRows.push_back(std::move(row));
                continue;
            }

            row.applied = true;
            out.supportRows.push_back(std::move(row));
            for (const auto& added : supDef->addSkillTypes) {
                extraTypes.insert(added);
            }

            if (supLv->costMultiplier > 0.0 && std::isfinite(supLv->costMultiplier)) {
                const auto factor = SupportCostFactor(*supLv);
                manaMult *= factor;
                if (supDef->id != "sup.Efficiency2") withoutEfficiency *= factor;
            }
            const auto s = SummarizeGen1SupportEffect(*supLv);
            if (generation == 1) {
                out.hitKind.supportDamage.Include(*supLv);
                out.poisonChancePct += s.poisonChancePct;
                out.heavyStunCharges += s.heavyStunCharges;
                out.cannotPoison |= supLv->GetStat("base_deal_no_chaos_damage") != 0.0;
            }
            if (s.projectilesFork) {
                out.forkEnabled = true;
            }
            if (s.forkedProjectileDamageMorePct != 0.0) {
                forkDmgMult *= (1.0 + s.forkedProjectileDamageMorePct / 100.0);
            }
            addChains += s.additionalChains;
            out.afterChainDamageMult *= s.afterChainDamageMult;
            if (s.hitDamageMorePct != 0.0) {
                dmgMore *= (1.0 + s.hitDamageMorePct / 100.0);
            }
            pierceChanceSum += s.pierceChancePct;
            flatPierce += static_cast<std::int32_t>(
                std::llround(supLv->GetStat("projectile_base_number_of_targets_to_pierce", 0.0)));
            if (s.piercedEnemyDamageMorePct != 0.0) {
                pierceDmgMult *= (1.0 + s.piercedEnemyDamageMorePct / 100.0);
            }
            addProj += s.additionalProjectiles;
            if (s.damageMorePct != 0.0) {
                dmgMore *= (1.0 + s.damageMorePct / 100.0);
            }
            if (s.skillSpeedMorePct != 0.0) {
                castSpeedMore *= (1.0 + s.skillSpeedMorePct / 100.0);
            }
            echoCascades += s.echoCascades;
            echoedAreaIncPct += s.echoedAreaOfEffectIncPct;
            if (s.castSpeedMorePct != 0.0) {
                castSpeedMore *= (1.0 + s.castSpeedMorePct / 100.0);
            }
            if (s.isSealedSkill) {
                out.isSealedSkill = true;
            }
            maxSeals += s.maxSeals;
            sealIntervalPct += s.sealGainIntervalPctOfCastTime;
            repeatsPerSeal += s.repeatsPerBrokenSeal;
            if (s.repeatUseDamageMorePct != 0.0) {
                repeatDmgMult *= (1.0 + s.repeatUseDamageMorePct / 100.0);
            }
            if (s.cannotCrit) {
                out.cannotCrit = true;
            }
            if (s.spellHitDamageMorePct != 0.0) {
                dmgMore *= (1.0 + s.spellHitDamageMorePct / 100.0);
            }
            incAreaPct += s.areaOfEffectIncPct;
            if (s.areaOfEffectMorePct != 0.0) {
                areaMore *= (1.0 + s.areaOfEffectMorePct / 100.0);
            }
            if (const double v = supLv->GetStat("support_area_concentrate_area_damage_+%_final", 0.0); v != 0.0) {
                areaDmgMore *= (1.0 + v / 100.0);
            }
            if (const double v = supLv->GetStat("support_increased_area_damage_+%_final", 0.0); v != 0.0) {
                areaDmgMore *= (1.0 + v / 100.0);
            }
            if (s.critChanceMorePct != 0.0) {
                critChanceMore *= (1.0 + s.critChanceMorePct / 100.0);
            }
            if (s.critDamageBonusMorePct != 0.0) {
                critBonusMore *= (1.0 + s.critDamageBonusMorePct / 100.0);
            }
            for (std::size_t dt = 0; dt < out.penetrationPct.size(); ++dt) {
                out.penetrationPct[dt] += s.penetrationPct[dt];
            }
            castSpeedIncPct += s.castSpeedIncPct;
        }

        // 패시브 트리·장비 보정(치명타 불가만 반영; 전역 원소 관통은 MonsterRuntime이 snap->penetrationPct로 직접 적용하므로 이중 합산 금지)
        constexpr double kBaseNativeSpellCritPct = 5.0;
        const double baseCritBonusPct = ActiveRuleValues().critical.playerBonusPercent;
        if (snap && snap->resoluteTechnique) {
            out.cannotCrit = true;
        }

        out.damageMult = std::clamp(dmgMore * (desc.isArea ? areaDmgMore : 1.0), 0.10, 10.0);
        out.areaDamageMult = std::clamp(areaDmgMore, 0.10, 5.0);
        out.critChancePct = out.cannotCrit ? 0.0 : std::clamp(kBaseNativeSpellCritPct * critChanceMore, 0.0, 100.0);
        out.critDamageBonusPct = std::max(0.0, baseCritBonusPct * critBonusMore);

        out.additionalProjectiles = static_cast<std::uint8_t>(std::clamp(addProj, 0, kMaxAdditionalProjectiles));
        out.pierceCount = static_cast<std::uint8_t>(std::clamp<std::int32_t>(
            flatPierce + static_cast<std::int32_t>(std::floor(pierceChanceSum / 100.0)), 0, kMaxPierceCount));
        out.pierceChancePct = std::clamp(pierceChanceSum - std::floor(pierceChanceSum / 100.0) * 100.0, 0.0, 100.0);
        out.piercedEnemyDamageMult = std::clamp(pierceDmgMult, 0.10, 5.0);
        out.forkedDamageMult = std::clamp(forkDmgMult, 0.10, 5.0);
        out.chainCount = static_cast<std::uint8_t>(std::clamp(addChains, 0, kMaxChainCount));

        out.echoCascades = static_cast<std::uint8_t>(std::clamp(echoCascades, 0, 4));
        const double baseAreaFactor = std::max(0.10, (1.0 + incAreaPct / 100.0) * areaMore);
        out.areaMult = std::sqrt(baseAreaFactor);
        const double echoAreaFactor = std::max(0.10, (1.0 + (incAreaPct + echoedAreaIncPct) / 100.0) * areaMore);
        out.echoedAreaMult = std::sqrt(echoAreaFactor);

        out.maxSeals = static_cast<std::uint8_t>(std::clamp(maxSeals, 0, 6));
        const double effectiveCastSec = std::max(0.15, desc.baseChargeTime > 0.0 ? desc.baseChargeTime : 0.65);
        if (snap && generation == 1) IncludeLinkedColours(out.hitKind.supportDamage, slot, pack, *snap);
        out.castSpeedIncPct = castSpeedIncPct + out.hitKind.supportDamage.linkedSpeedIncPct;
        out.castSpeedMoreMult = castSpeedMore;
        out.castSpeedMult = NativeCastSpeedMult(out, nullptr, DamageType::Count);
        // 봉인 간격은 기본 시전 시간의 비율이라 시전 속도와 무관하다. 젬 주문(StatEngine)과 같은 규칙이다.
        out.sealGainIntervalSec = (sealIntervalPct > 0.0)
            ? std::max(0.20, effectiveCastSec * (sealIntervalPct / 100.0))
            : std::max(0.50, effectiveCastSec * 2.0);
        if (snap && generation == 1 && snap->passiveAilments.choiceRules)
            out.sealGainIntervalSec = snap->passiveAilments.weaponNodes.SealInterval(out.sealGainIntervalSec);
        out.repeatsPerBrokenSeal = static_cast<std::uint8_t>(std::clamp(repeatsPerSeal, 0, 6));
        out.repeatDamageMult = std::clamp(repeatDmgMult, 0.10, 5.0);
        if (payment == NativeSpellPayment::Meta) {
            // 결정 302. 발동은 엔진이 매지카를 차감하지 않으므로 감소를 포함한 전액을 DLL이 지불한다.
            out.manaCostMult = std::clamp(manaMult, 0.50, 4.0);
        } else {
            // 다른 보조의 추가 비용을 효율 II로 줄일 수 있다. 소켓 순서와 무관하게 곱을 다 낸 뒤 하한을 둔다.
            out.manaCostMult = NativeHandCostMultiplier(manaMult, desc.isRepeatable);
            out.manaCostFloor = out.manaCostMult == 1.0 && manaMult != 1.0;
            if (out.manaCostMult >= NativeHandCostMultiplier(withoutEfficiency, desc.isRepeatable)) {
                for (auto& row : out.supportRows) {
                    if (!row.applied || row.gemId != "sup.Efficiency2") continue;
                    row.applied = false;
                    row.reason = !desc.isRepeatable ? "집중 주문의 초당 매지카 비용은 그대로입니다." :
                        "원본 주문에서 줄일 수 있는 추가 매지카 비용이 없습니다.";
                }
            }
        }
        out.hitKind.projectile = desc.isProjectile;
        out.hitKind.area = desc.isArea;
        out.hitKind.channelling = !desc.isRepeatable;
        return out;
    }

    DamageType NativeSpellElement(const NativeSpellDescriptor& desc) noexcept
    {
        return desc.isLightning ? DamageType::Lightning : desc.isCold ? DamageType::Cold : desc.isFire ? DamageType::Fire :
            desc.isChaos ? DamageType::Chaos : DamageType::Count;
    }

    DamagePacket NativeSpellBasePacket(DamageType type, double damage) noexcept
    {
        DamagePacket out;
        if (type != DamageType::Count) {
            out.byType[static_cast<std::size_t>(type)] = { damage, damage };
        } else {
            for (const auto element : { DamageType::Fire, DamageType::Cold, DamageType::Lightning })
                out.byType[static_cast<std::size_t>(element)] = { damage / 3.0, damage / 3.0 };
        }
        return out;
    }

    NativeSpellCritical ResolveNativeSpellCritical(const NativeSpellAugmentStats& aug, const StatSnapshot* stats) noexcept
    {
        NativeSpellCritical out{ aug.cannotCrit ? 0.0 : aug.critChancePct, aug.critDamageBonusPct };
        if (stats && stats->poe2Passives) {
            const auto& bonuses = stats->nativeHits;
            // aug.critChancePct already contains the support multiplier on the 5% base.
            if (stats->passiveAilments.choiceRules && !aug.cannotCrit)
                out.chancePct *= stats->passiveAilments.weaponNodes.SpellBaseCrit(5.0) / 5.0;
            out.chancePct = std::clamp(out.chancePct * (1.0 + (bonuses.spellCritChanceIncPct +
                aug.hitKind.supportDamage.linkedCritIncPct) / 100.0) * bonuses.spellCritChanceMoreMult, 0.0, 100.0);
            out.bonusPct = std::max(0.0, (out.bonusPct + bonuses.spellCritBonusPct) * bonuses.spellCritBonusFactor);
        }
        return out;
    }

    TargetCriticalBonus NativeSpellTargetCritical(const NativeSpellAugmentStats& aug, const StatSnapshot& stats) noexcept
    {
        if (!stats.poe2Passives || aug.cannotCrit) return {};
        const auto& p = stats.passiveAilments;
        return TargetCriticalBonus::From(p, aug.critDamageBonusPct + stats.nativeHits.spellCritBonusPct,
            p.globalCritBonusIncPct + p.spellCritBonusIncPct, stats.nativeHits.spellCritLifeFactor);
    }

    TargetCriticalBonus EngineWeaponTargetCritical(const StatSnapshot& stats, bool bow, double weaponBonusPct) noexcept
    {
        // Skyrim has already applied its critical hit. Use the same reference bonus
        // as the existing bow correction and never apply a second base critical.
        const auto& p = stats.passiveAilments;
        const double inc = bow ? p.weapons[static_cast<std::size_t>(PassiveWeapon::Bow)].critBonusIncPct : 0.0;
        return TargetCriticalBonus::From(p, ActiveRuleValues().critical.playerBonusPercent + weaponBonusPct +
            (!bow && stats.twoHandMelee ? p.equipment.twoHandCritBonusPct : 0.0), inc);
    }

    NativeCritical NativeWeaponCritical(const StatSnapshot& stats, const WeaponLocalStats& weapon,
        const PassiveWeaponStats* nodes, double chanceIncPct, double linkedCritIncPct, bool twoHandMelee) noexcept
    {
        if (stats.resoluteTechnique) return {};
        const double engineBonus = ActiveRuleValues().critical.playerBonusPercent;
        const double bonus = std::max(0.0, (engineBonus + weapon.critDamageBonusPct +
            (twoHandMelee ? stats.passiveAilments.equipment.twoHandCritBonusPct : 0.0)) *
            (1.0 + (nodes ? nodes->critBonusIncPct : 0.0) / 100.0));
        const double increased = chanceIncPct + linkedCritIncPct + (nodes ? nodes->critChanceIncPct : 0.0);
        return { std::max(0.0, weapon.hit.critChancePct + stats.bowWeaponBaseCritChancePct * increased / 100.0),
            (100.0 + bonus) / (100.0 + engineBonus), 1.0 + bonus / 100.0 };
    }

    WeaponHitScale StatSnapshot::NativeWeaponHit(const WeaponLocalStats& weapon, bool connected) const noexcept
    {
        auto scale = weapon.hit;
        if (connected) {
            scale.byType[static_cast<std::size_t>(DamageType::Physical)] *= 1.0 + weapon.temperQualityPct / 100.0;
            scale.AddFlat(addedAttackDamage);
        }
        return scale;
    }

    double NativeIncreaseMult(const DamagePacket& base, const StatSnapshot* stats, const NativeHitKind& kind) noexcept
    {
        const double total = base.TotalAverage();
        if (!stats || !stats->poe2Passives || !(total > 0.0)) {
            return 1.0;
        }
        if (kind.supportDamage.Active() || kind.physicalMore != 1.0) {
            auto packet = base;
            TargetAilmentHitDamage target;
            ApplyNativeHitBonuses(packet, *stats, kind, !kind.attack &&
                base.byType[static_cast<std::size_t>(DamageType::Fire)].Average() == total, false, target);
            return packet.TotalAverage() / total;
        }
        const auto increased = stats->NativeHits(kind.offHand).IncreasedPct(kind);
        double scaled = 0.0;
        for (std::size_t i = 0; i < base.byType.size(); ++i) {
            scaled += base.byType[i].Average() * std::max(0.0, 1.0 + increased[i] / 100.0);
        }
        return scaled / total;
    }

    double NativeCastSpeedMult(const NativeSpellAugmentStats& aug, const StatSnapshot* stats, DamageType type) noexcept
    {
        const double passive = stats ? stats->nativeHits.CastSpeedIncPct(type) : 0.0;
        return std::clamp((1.0 + (aug.castSpeedIncPct + passive) / 100.0) * aug.castSpeedMoreMult, 0.25, 4.0);
    }

    double NativeShotDamageScale(
        const NativeSpellAugmentStats& aug, bool forkedProjectile, bool piercedBefore, bool sealRepeat) noexcept
    {
        if (!aug.valid) {
            return 1.0;
        }
        return NativeShotDamageScale(aug.forkedDamageMult, aug.piercedEnemyDamageMult, aug.repeatDamageMult,
            forkedProjectile, piercedBefore, sealRepeat);
    }

    double NativeShotDamageScale(double forkedDamageMult, double piercedEnemyDamageMult, double repeatDamageMult,
        bool forkedProjectile, bool piercedBefore, bool sealRepeat) noexcept
    {
        double scale = ProjectileHitDamageMultiplier(forkedDamageMult, piercedEnemyDamageMult, forkedProjectile, piercedBefore);
        if (sealRepeat && std::isfinite(repeatDamageMult)) {
            scale *= std::max(0.0, repeatDamageMult);
        }
        return std::isfinite(scale) ? std::clamp(scale, 0.01, 10.0) : 1.0;
    }

    bool NativeAreaSizeSupportIgnored(const NativeSpellAugmentStats& aug) noexcept
    {
        constexpr double kEps = 0.005;
        return aug.valid && (std::abs(aug.areaMult - 1.0) > kEps || std::abs(aug.echoedAreaMult - aug.areaMult) > kEps);
    }
}
