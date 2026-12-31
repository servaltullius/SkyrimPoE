#include "core/PowerSkills.h"

#include "core/AllyPassives.h"

#include "core/DataPack.h"
#include "core/Types.h"

#include <cmath>
#include <limits>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();
        constexpr std::string_view kIronWardGemId = "gem.IronWard";

        template <class... T>
        bool AllPositive(T... values) noexcept
        {
            return ((std::isfinite(values) && values > 0.0) && ...);
        }

        struct Rows
        {
            const SkillEffectDefinition* gem = nullptr;
            const GemLevelData* primary = nullptr;
            std::uint8_t level = 0;
        };

        std::optional<Rows> FindRows(const DataPack& pack, std::string_view id, std::uint8_t level,
            const SkillLevelBonuses& bonuses, std::uint8_t quality)
        {
            const auto* gem = pack.FindGem(std::string(id), 1, quality);
            if (!gem || level < 1 || level > kMaxGemLevel) return std::nullopt;
            level = gem->CalculationLevel(level, bonuses);
            const auto* row = gem->GetCalculationRow(level);
            return row ? std::optional(Rows{ gem, row, level }) : std::nullopt;
        }
    }

    PowerKind PowerKindOf(std::string_view gemId) noexcept
    {
        if (gemId == kIronWardGemId) return PowerKind::IronWard;
        if (gemId == kWarBannerGemId) return PowerKind::Banner;
        if (gemId == kSnipersMarkGemId) return PowerKind::Mark;
        if (gemId == kSoulOfferingGemId) return PowerKind::Offering;
        if (gemId == "gem.FreezingMark") return PowerKind::FreezingMark;
        if (gemId == "gem.Sandblast") return PowerKind::Sandblast;
        if (gemId == "gem.InfernalCry") return PowerKind::InfernalCry;
        if (gemId == "gem.WhispersOfTheDamned") return PowerKind::WhispersOfTheDamned;
        if (gemId == "gem.RendingDash") return PowerKind::SwordAction;
        if (gemId == "gem.ShockAndAwe") return PowerKind::SwordAction;
        if (gemId == "gem.SlicingWinds") return PowerKind::SwordAction;
        if (gemId == "gem.GladiatorsProwess") return PowerKind::SwordAction;
        if (gemId == "gem.EchoingStrikes") return PowerKind::SwordAction;
        if (gemId == "gem.BladeConduit") return PowerKind::SwordAction;
        if (gemId == "gem.Earthrend") return PowerKind::SwordAction;
        if (gemId == "gem.BloodiedBlade") return PowerKind::SwordAction;
        if (gemId == "gem.Shroud") return PowerKind::Dagger;
        if (gemId == "gem.Eclipse") return PowerKind::Dagger;
        if (gemId == "gem.WhirlingBlades") return PowerKind::Dagger;
        if (gemId == "gem.BladeOfNight") return PowerKind::Dagger;
        if (gemId == "gem.ShadowAssault") return PowerKind::Dagger;
        if (gemId == "gem.EtherealKnives") return PowerKind::Dagger;
        if (gemId == "gem.BladeVortex") return PowerKind::Dagger;
        if (gemId == "gem.LeapSlam") return PowerKind::Crush;
        if (gemId == "gem.Sunder") return PowerKind::Crush;
        if (gemId == "gem.Earthshatter") return PowerKind::Crush;
        if (gemId == "gem.ResonatingShield") return PowerKind::Crush;
        if (gemId == "gem.ForgeHammer") return PowerKind::Crush;
        if (gemId == "gem.ArmourBreaker") return PowerKind::Crush;
        if (gemId == "gem.Barrage") return PowerKind::Barrage;
        if (gemId == "gem.IceTippedArrows") return PowerKind::IceTippedArrows;
        if (gemId == "gem.Intimidate") return PowerKind::Rally;
        if (gemId == "gem.AncestralCry") return PowerKind::Rally;
        if (gemId == "gem.Convalescence") return PowerKind::Recovery;
        if (gemId == "gem.PainOffering") return PowerKind::Retinue;
        if (gemId == "gem.SkeletalStormMage") return PowerKind::Retinue;
        if (gemId == "gem.Pounce") return PowerKind::Retinue;
        if (gemId == "gem.DefianceBanner") return PowerKind::Banner;
        if (gemId == "gem.DreadBanner") return PowerKind::Banner;
        return PowerKind::None;
    }

    PowerKind PowerKindOf(const SkillEffectDefinition& def, std::uint32_t gemGeneration) noexcept
    {
        if (def.kind == GemKind::Guard) return PowerKind::Guard;
        return gemGeneration == 1 ? PowerKindOf(def.id) : PowerKind::None;
    }

    std::optional<BannerSkill> ReadBannerSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        return ReadBannerSkill(pack, kWarBannerGemId, level, bonuses, quality);
    }

    BannerClock::Result BannerClock::Advance(double dt, bool present, bool covered, double lingerSeconds) noexcept
    {
        if (!present || !(remaining > 0) || !std::isfinite(remaining)) {
            *this = {};
            return Result::Cancelled;
        }
        if (dt > 0 && std::isfinite(dt)) {
            elapsed += dt;
            remaining -= dt;
            if (remaining <= 0) {
                *this = {};
                return Result::Expired;
            }
            inside = covered;
            linger = BannerLingerRemaining(linger, lingerSeconds, inside, dt);
        }
        return Result::Active;
    }

    std::optional<BannerSkill> ReadBannerSkill(const DataPack& pack, std::string_view id, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        constexpr std::array effects{ "WarBannerPlayer", "DefianceBannerPlayer", "DreadBannerPlayer" };
        const auto index = BannerIndex(id);
        if (!index) return {};
        const auto rows = FindRows(pack, id, level, bonuses, quality);
        const auto* planted = rows ? rows->gem->FindAdditionalEffect(effects[*index]) : nullptr;
        const auto* row = planted ? planted->GetLevel(rows->level) : nullptr;
        if (!row) return std::nullopt;
        BannerSkill skill{
            .gloryCost = row->GetStat("active_skill_requires_X_glory", kMissing),
            .gloryPerPower = row->GetStat("active_skill_generates_mp_%_glory_per_attack_hit", kMissing) / 100.0,
            .uniqueGloryMult = 1.0 + row->GetStat("glory_generated_from_unique_monsters_+%_final", kMissing) / 100.0,
            .radiusPoe = row->GetStat("active_skill_base_area_of_effect_radius", kMissing),
            .durationSec = row->GetStat("base_skill_effect_duration", kMissing) / 1000.0,
        };
        if (!AllPositive(skill.gloryCost, skill.gloryPerPower, skill.uniqueGloryMult, skill.radiusPoe, skill.durationSec)) return {};
        auto& buff = skill.buff;
        if (id == kWarBannerGemId) {
            buff.attackDamageMorePct = row->GetStat("base_skill_buff_attack_damage_+%_final_to_apply", kMissing);
            buff.accuracyIncPct = row->GetStat("base_skill_buff_banner_accuracy_+%_to_apply", kMissing);
            buff.attackSpeedIncPct = row->GetStat("base_skill_buff_banner_attack_speed_+%_to_apply", kMissing);
            if (!AllPositive(buff.attackDamageMorePct, buff.accuracyIncPct, buff.attackSpeedIncPct)) return {};
        } else if (id == "gem.DefianceBanner") {
            buff.armourEvasionMorePct = row->GetStat("base_skill_buff_armour_evasion_+%_final_to_apply", kMissing);
            buff.movementIncPct = row->GetStat("base_skill_buff_movement_speed_+%_to_apply", kMissing);
            if (!AllPositive(buff.armourEvasionMorePct, buff.movementIncPct)) return {};
        } else {
            buff.ailmentThresholdMorePct = row->GetStat("base_skill_buff_ailment_threshold_+%_final_to_apply", kMissing);
            buff.maximumElementalResistancePct = row->GetStat("base_skill_buff_additional_maximum_all_elemental_resistances_%_to_apply", kMissing);
            buff.flaskChargesPerMinute = row->GetStat("base_skill_buff_flask_charge_per_min_to_apply", kMissing);
            if (!AllPositive(buff.ailmentThresholdMorePct, buff.maximumElementalResistancePct, buff.flaskChargesPerMinute)) return {};
        }
        return skill;
    }

    std::optional<MarkSkill> ReadMarkSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        const auto rows = FindRows(pack, kSnipersMarkGemId, level, bonuses, quality);
        if (!rows) return std::nullopt;
        const MarkSkill skill{ rows->primary->GetStat("base_skill_effect_duration", kMissing) / 1000.0,
            rows->primary->GetStat("enemy_additional_critical_strike_multiplier_against_self", kMissing) };
        return AllPositive(skill.durationSec, skill.critBonusPct) ? std::optional(skill) : std::nullopt;
    }

    std::optional<OfferingSkill> ReadOfferingSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        const auto rows = FindRows(pack, kSoulOfferingGemId, level, bonuses, quality);
        if (!rows) return std::nullopt;
        const OfferingSkill skill{ rows->primary->GetStat("base_skill_effect_duration", kMissing) / 1000.0,
            rows->primary->GetStat("power_offering_buff_spell_damage_+%", kMissing) };
        return AllPositive(skill.durationSec, skill.spellDamageIncPct) ? std::optional(skill) : std::nullopt;
    }

    unsigned MarkFrenzyCharges(MonsterRarity rarity, bool isBossOrDragon) noexcept
    {
        if (isBossOrDragon) return 3;
        return rarity == MonsterRarity::Rare ? 2 : 1;
    }

    unsigned MonsterPower(MonsterRarity rarity, bool isBossOrDragon) noexcept
    {
        if (isBossOrDragon) return 20;
        return rarity == MonsterRarity::Rare ? 5 : rarity == MonsterRarity::Magic ? 2 : 1;
    }
}
