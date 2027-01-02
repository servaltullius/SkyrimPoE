#include "core/Gen1ItemStats.h"

#include "core/Gen1ItemRoll.h"
#include "core/PassiveTree.h"
#include "core/StatEngine.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <numeric>

namespace SkyrimPoE::Core
{
    std::optional<Gen1EquipmentCategory> ClassifyGen1Equipment(SkyrimWeaponKind weapon)
    {
        switch (weapon) {
        case SkyrimWeaponKind::OneHandSword:
        case SkyrimWeaponKind::OneHandAxe:
        case SkyrimWeaponKind::OneHandMace:
        case SkyrimWeaponKind::OneHandDagger:
            return Gen1EquipmentCategory{ Gen1ItemFamily::OneHandMelee, std::nullopt };
        case SkyrimWeaponKind::TwoHandSword:
        case SkyrimWeaponKind::TwoHandAxe:
            return Gen1EquipmentCategory{ Gen1ItemFamily::TwoHandMelee, std::nullopt };
        case SkyrimWeaponKind::Bow:
            return Gen1EquipmentCategory{ Gen1ItemFamily::Bow, std::nullopt };
        case SkyrimWeaponKind::Crossbow:
            return Gen1EquipmentCategory{ Gen1ItemFamily::Crossbow, std::nullopt };
        case SkyrimWeaponKind::Staff:
            return Gen1EquipmentCategory{ Gen1ItemFamily::Staff, std::nullopt };
        default:
            return std::nullopt;
        }
    }

    std::optional<Gen1EquipmentCategory> ClassifyGen1Equipment(EquipSlot slot, DefenseSubtype subtype)
    {
        if (slot == EquipSlot::Amulet) {
            return Gen1EquipmentCategory{ Gen1ItemFamily::Amulet, std::nullopt };
        }
        if (slot == EquipSlot::Ring1 || slot == EquipSlot::Ring2) {
            return Gen1EquipmentCategory{ Gen1ItemFamily::Ring, std::nullopt };
        }

        Gen1Defence defence;
        switch (subtype) {
        case DefenseSubtype::Armour: defence = Gen1Defence::Heavy; break;
        case DefenseSubtype::Evasion: defence = Gen1Defence::Light; break;
        case DefenseSubtype::EnergyShield: defence = Gen1Defence::Clothing; break;
        default: return std::nullopt;
        }

        switch (slot) {
        case EquipSlot::Helmet:
            return Gen1EquipmentCategory{ Gen1ItemFamily::Helmet, defence };
        case EquipSlot::Body:
            return Gen1EquipmentCategory{ Gen1ItemFamily::Body, defence };
        case EquipSlot::Gloves:
            return Gen1EquipmentCategory{ Gen1ItemFamily::Gloves, defence };
        case EquipSlot::Boots:
            return Gen1EquipmentCategory{ Gen1ItemFamily::Boots, defence };
        case EquipSlot::OffHand:
            if (defence != Gen1Defence::Clothing) {
                return Gen1EquipmentCategory{ Gen1ItemFamily::Shield, defence };
            }
            break;
        default:
            break;
        }
        return std::nullopt;
    }

    std::string Gen1EquipmentArt(const Gen1EquipmentCategory& category, const WeaponClassification& weapon)
    {
        const auto armour = [&](std::string_view part) {
            const auto defence = category.defence.value_or(Gen1Defence::Heavy);
            return std::string{ part } + (defence == Gen1Defence::Heavy ? "_heavy" : defence == Gen1Defence::Light ? "_light" : "_cloth");
        };
        switch (category.family) {
        case Gen1ItemFamily::OneHandMelee:
        case Gen1ItemFamily::TwoHandMelee:
            switch (weapon.kind) {
            case SkyrimWeaponKind::OneHandDagger: return "dagger";
            case SkyrimWeaponKind::OneHandAxe:    return "axe";
            case SkyrimWeaponKind::OneHandMace:   return "mace";
            case SkyrimWeaponKind::TwoHandSword:  return "greatsword";
            case SkyrimWeaponKind::TwoHandAxe:    return weapon.isWarhammer ? "warhammer" : "battleaxe";
            default:                              return "sword";
            }
        case Gen1ItemFamily::Bow:      return "bow";
        case Gen1ItemFamily::Crossbow: return "crossbow";
        case Gen1ItemFamily::Staff:    return "staff";
        case Gen1ItemFamily::Shield:   return armour("shield");
        case Gen1ItemFamily::Helmet:   return armour("helm");
        case Gen1ItemFamily::Body:     return armour("body");
        case Gen1ItemFamily::Gloves:   return armour("gloves");
        case Gen1ItemFamily::Boots:    return armour("boots");
        case Gen1ItemFamily::Amulet:   return "amulet";
        case Gen1ItemFamily::Ring:     return "ring";
        case Gen1ItemFamily::Belt:     return "belt";
        case Gen1ItemFamily::Jewel:    return "jewel";
        }
        return {};
    }

    Gen1HandLayout GetGen1HandLayout(SkyrimWeaponKind right, SkyrimWeaponKind left, bool hasShield) noexcept
    {
        using enum SkyrimWeaponKind;
        if (IsTwoHanded(right)) {
            return { false, std::nullopt };
        }
        if (hasShield || IsTwoHanded(left) || left == NotAWeapon || left == HandToHand) {
            return {};
        }
        if (left == Staff && (right == NotAWeapon || right == HandToHand)) {
            return { true, EquipSlot::MainHand };
        }
        return { true, EquipSlot::OffHand };
    }

    double Gen1ArmourMaterial(Gen1Defence defence, double rating, double lowest, double highest) noexcept
    {
        if (defence == Gen1Defence::Clothing) {
            return 1.1;
        }
        if (!std::isfinite(rating) || !std::isfinite(lowest) || !std::isfinite(highest) || !(highest > lowest)) {
            return 1.0;
        }
        return 0.9 + 0.4 * std::clamp((rating - lowest) / (highest - lowest), 0.0, 1.0);
    }

    namespace
    {
        using Json = nlohmann::json;
        using Values = std::span<const double>;

        const Gen1ItemBase* SelectEquipmentCurveBase(const Gen1ItemPack& pack, Gen1EquipmentCategory category,
            std::uint32_t exileLevel)
        {
            switch (category.family) {
            case Gen1ItemFamily::Amulet:
            case Gen1ItemFamily::Ring:
            case Gen1ItemFamily::Belt:
            case Gen1ItemFamily::Jewel:
                return nullptr;
            default:
                return SelectGen1UntrackedBase(pack, category.family, category.defence, exileLevel);
            }
        }

        struct LocalModifiers
        {
            double allyArmourPct = 0.0;
            double flatArmour = 0;
            double flatEvasion = 0;
            double flatEs = 0;
            double incArmour = 0;
            double incEvasion = 0;
            double incEs = 0;
            double incBlock = 0;
            double addedPhysicalMin = 0;
            double addedPhysicalMax = 0;
            double incPhysical = 0;
            double fireMin = 0;
            double fireMax = 0;
            double coldMin = 0;
            double coldMax = 0;
            double lightningMin = 0;
            double lightningMax = 0;
            double incAttackSpeed = 0;
            double critChance = 0;
            double incCrit = 0;
            WeaponLocalStats weapon;
            double reducedRequirements = 0;
        };

        using LocalField = double& (*)(LocalModifiers&);
        using NamedLocalField = std::pair<std::string_view, LocalField>;
        template <auto Field>
        double& Local(LocalModifiers& modifiers) { return modifiers.*Field; }
        template <auto Field>
        double& WeaponLocal(LocalModifiers& modifiers) { return modifiers.weapon.*Field; }
        constexpr NamedLocalField kLocalFields[]{
            { "local.flatArmour", Local<&LocalModifiers::flatArmour> },
            { "local.flatEvasion", Local<&LocalModifiers::flatEvasion> },
            { "local.flatEnergyShield", Local<&LocalModifiers::flatEs> },
            { "local.incArmourPct", Local<&LocalModifiers::incArmour> },
            { "local.incEvasionPct", Local<&LocalModifiers::incEvasion> },
            { "local.incEnergyShieldPct", Local<&LocalModifiers::incEs> },
            { "local.incBlockChancePct", Local<&LocalModifiers::incBlock> },
            { "local.addedPhysicalMin", Local<&LocalModifiers::addedPhysicalMin> },
            { "local.addedPhysicalMax", Local<&LocalModifiers::addedPhysicalMax> },
            { "local.incPhysicalDamagePct", Local<&LocalModifiers::incPhysical> },
            { "local.addedFireMin", Local<&LocalModifiers::fireMin> },
            { "local.addedFireMax", Local<&LocalModifiers::fireMax> },
            { "local.addedColdMin", Local<&LocalModifiers::coldMin> },
            { "local.addedColdMax", Local<&LocalModifiers::coldMax> },
            { "local.addedLightningMin", Local<&LocalModifiers::lightningMin> },
            { "local.addedLightningMax", Local<&LocalModifiers::lightningMax> },
            { "local.incAttackSpeedPct", Local<&LocalModifiers::incAttackSpeed> },
            { "local.baseCritChancePct", Local<&LocalModifiers::critChance> },
            { "local.incCritChancePct", Local<&LocalModifiers::incCrit> },
            { "local.critDamageBonusPct", WeaponLocal<&WeaponLocalStats::critDamageBonusPct> },
            { "local.lifeLeechPct", WeaponLocal<&WeaponLocalStats::lifeLeechPct> },
            { "local.manaLeechPct", WeaponLocal<&WeaponLocalStats::manaLeechPct> },
            { "local.lifePerHit", WeaponLocal<&WeaponLocalStats::lifePerHit> },
            { "local.stunBuildupIncPct", WeaponLocal<&WeaponLocalStats::stunBuildupIncPct> },
            { "local.reducedAttributeRequirementsPct", Local<&LocalModifiers::reducedRequirements> }
        };

        bool ApplyLocalLine(LocalModifiers& modifiers, std::string_view keys, Values values)
        {
            if (keys.empty() || values.empty()) {
                return false;
            }
            std::array<LocalField, std::size(kLocalFields)> fields;
            std::size_t count = 0;
            while (!keys.empty()) {
                const auto comma = keys.find(',');
                const auto key = keys.substr(0, comma);
                const auto field = std::ranges::find(kLocalFields, key, &NamedLocalField::first);
                if (field == std::end(kLocalFields) || count == fields.size()) {
                    return false;
                }
                fields[count++] = field->second;
                if (comma == std::string_view::npos) {
                    break;
                }
                keys.remove_prefix(comma + 1);
                if (keys.empty()) {
                    return false;
                }
            }
            // A hybrid defence % applies the same roll to several fields. Damage ranges give one roll per endpoint.
            if (values.size() != 1 && values.size() != count) {
                return false;
            }
            for (std::size_t i = 0; i < count; ++i) {
                fields[i](modifiers) += values[values.size() == 1 ? 0 : i];
            }
            return true;
        }

        // 장비 고정 줄 가운데 다른 접사와 문구를 나눠 쓰지 않는 효과. 검증한 장비, 문구, 굴림 범위에서만 작동한다.
        struct FixedLine
        {
            std::string_view statKey;
            Gen1LineScope scope;
            std::string_view textTemplate;
            std::array<std::string_view, 3> baseIds;
            void (*apply)(LocalModifiers& local, PassiveStatTotals& global, double roll);
            double minRoll = 0.0;  // maxRoll이 0이면 굴림값이 없는 줄
            double maxRoll = 0.0;
        };
        constexpr auto kLocal = Gen1LineScope::Local;
        constexpr auto kGlobal = Gen1LineScope::Global;
        constexpr FixedLine kFixedLines[]{
            { "local.bowRainIncreasedPct", kLocal, "Bow Rain Skills fire 50% increased number of Projectiles",
                { "base.Artillery_Bow", "base.Obliterator_Bow" },
                [](auto& l, auto&, double) { l.weapon.bowRainIncreasedPct = 50.0; } },
            { "local.additionalBolts", kLocal, "Loads an additional bolt",
                { "base.Bleak_Crossbow", "base.Engraved_Crossbow", "base.Varnished_Crossbow" },
                [](auto& l, auto&, double) { l.weapon.additionalBolts = 1; } },
            { "local.rainAdditionalCount", kLocal, "Rain Skills fire an additional Projectile",
                { "base.Dyad_Crossbow", "base.Gemini_Crossbow", "base.Twin_Crossbow" },
                [](auto& l, auto&, double) { l.weapon.rainAdditionalCount = 1; } },
            { "local.holyflame", kLocal, "Your Strikes are Holyflame Boosted once every 8 seconds",
                { "base.Lumen_Mace" }, [](auto& l, auto&, double) { l.weapon.holyflame = true; } },
            { "local.blackfire", kLocal, "20% more Ignite duration",
                { "base.Blackfire_Crossbow" }, [](auto& l, auto&, double) { l.weapon.blackfire = true; } },
            { "local.allyArmourPct", kLocal, "Grants #% of this item's Armour to Allies in your Presence",
                { "base.Champion_Cuirass" }, [](auto& l, auto&, double roll) { l.allyArmourPct = roll; }, 10, 15 },
            { "local.aimedShot", kLocal, "Aimed Shot",
                { "base.Dedalian_Crossbow" }, [](auto& l, auto&, double) { l.weapon.aimedShot = true; } },
            { "local.boltPierceCount", kLocal, "Bolts Pierce 1 additional target",
                { "base.Elegant_Crossbow", "base.Piercing_Crossbow" },
                [](auto& l, auto&, double) { l.weapon.pierceBolt = true; } },
            { "local.sunderChancePct", kLocal, "#% chance to Sunder Fully Broken Armour on hit",
                { "base.Morning_Star" }, [](auto& l, auto&, double roll) { l.weapon.sunderChancePct = roll; }, 15, 20 },
            { "local.flatArmourBreak", kLocal, "Break # Armour on Hit",
                { "base.Brigand_Mace" }, [](auto& l, auto&, double roll) { l.weapon.flatArmourBreak = roll; }, 15, 25 },
            { "local.flatArmourBreak", kLocal, "Break # Armour on Hit",
                { "base.Marauding_Mace" }, [](auto& l, auto&, double roll) { l.weapon.flatArmourBreak = roll; }, 150, 250 },
            { "local.projectileRangeIncPct", kLocal, "50% reduced Projectile Range",
                { "base.Double_Limb_Bow" }, [](auto& l, auto&, double) { l.weapon.projectileRangeIncPct = -50.0; } },
            { "local.maximumQualityBonus", kLocal, "+20% to Maximum Quality",
                { "base.Double_Limb_Bow" }, [](auto& l, auto&, double) { l.weapon.maximumQualityBonus = 20.0; } },
            { "local.mergingDoubleChancePct", kLocal, "#% chance to double Projectiles of Merging Skills",
                { "base.Esoteric_Crossbow" },
                [](auto& l, auto&, double roll) { l.weapon.mergingDoubleChancePct = roll; }, 15, 20 },
            { "local.attackRepeatChancePct", kLocal, "Repeatable Attacks have #% chance to Repeat an additional time",
                { "base.Greatbow" }, [](auto& l, auto&, double roll) { l.weapon.attackRepeatChancePct = roll; }, 20, 25 },
            { "local.meleeStrikeRangeIncPct", kLocal, "25% increased Melee Strike Range with this weapon",
                { "base.Spiked_Club" }, [](auto& l, auto&, double) { l.weapon.meleeStrikeRangeIncPct = 25.0; } },
            { "skillMovementPenaltyReductionPct", kGlobal,
                "#% reduced Movement Speed Penalty from using Skills while moving", { "base.Alloy_Crossbow" },
                [](auto& l, auto&, double roll) { l.weapon.skillMovementPenaltyReductionPct = roll; }, 10, 15 },
            { "avoidLightStun", kGlobal, "Cannot be Light Stunned",
                { "base.Colosseum_Plate" }, [](auto&, auto& g, double) { g.avoidLightStun = 1; } },
            { "ignoreArmourMovementPenalties", kGlobal, "Ignore all Movement Penalties from Armour",
                { "base.Exquisite_Vest" }, [](auto&, auto& g, double) { g.ignoreArmourMovementPenalties = 1; } },
            { "slamJaggedGroundChancePct", kGlobal, "25% chance for Slam Skills to create Jagged Ground",
                { "base.Construct_Hammer", "base.Fortified_Hammer" },
                [](auto&, auto& g, double) { g.slamJaggedGroundChancePct += 25; } },
            { "reckoningWhenHit", kGlobal, "Gain 1 Reckoning when Hit by an Enemy",
                { "base.Execratus_Hammer" }, [](auto&, auto& g, double) { g.reckoningWhenHit += 1; } },
            { "empoweredSlamAftershockChancePct", kGlobal, "#% Surpassing chance for Empowered Slams to cause an Aftershock",
                { "base.Plated_Mace", "base.Marching_Mace", "base.Crown_Mace" },
                [](auto&, auto& g, double roll) { g.empoweredSlamAftershockChancePct += roll; }, 20, 25 },
            { "intimidateWhenHitSeconds", kGlobal, "Intimidate Enemies for 4 seconds when they Hit you",
                { "base.Conqueror_Plate" }, [](auto&, auto& g, double) { g.intimidateWhenHitSeconds = 4.0; } },
            { "maxElementalInfusions", kGlobal, "+1 to maximum number of Elemental Infusions",
                { "base.Enlightened_Robe" }, [](auto&, auto& g, double) {
                    ++g.maxFireInfusionBonus;
                    ++g.maxColdInfusionBonus;
                    ++g.maxLightningInfusionBonus;
                } },
            { "temporaryMinionLimit", kGlobal, "Temporary Minion Skills have +# to Limit of Minions summoned",
                { "base.Corvus_Mantle" }, [](auto&, auto& g, double roll) { g.temporaryMinionLimit += roll; }, 1, 2 },
            { "accuracyFromIntelligence", kGlobal, "Gain Accuracy Rating equal to your Intelligence",
                { "base.Devout_Garb" }, [](auto&, auto& g, double) { g.accuracyFromIntelligence = 1; } },
            { "gloryWhenHit", kGlobal, "Generate 1 Glory when Hit by an Enemy",
                { "base.Gladiator_Armour" }, [](auto&, auto& g, double) { g.gloryWhenHit += 1; } },
            { "gloryOnKill", kGlobal, "Generate 1 Glory when you kill an enemy",
                { "base.Akoyan_Club", "base.Jade_Club" }, [](auto&, auto& g, double) { g.gloryOnKill += 1; } },
            { "gloryOnWarcry", kGlobal, "Skills generate # Glory when you Warcry",
                { "base.Glorious_Plate" }, [](auto&, auto& g, double roll) { g.gloryOnWarcry += roll; }, 3, 5 },
            { "offeringEffectIncPct", kGlobal, "Offering Skills have #% increased Buff effect",
                { "base.Havoc_Raiment" }, [](auto&, auto& g, double roll) { g.offeringEffectIncPct += roll; }, 20, 30 },
            { "additionalMarks", kGlobal, "Mark Skills have +1 to Limit",
                { "base.Heavy_Bow" }, [](auto&, auto& g, double) { g.additionalMarks += 1; } },
            { "markEffectIncPct", kGlobal, "#% increased Effect of your Mark Skills",
                { "base.Strider_Vest" }, [](auto&, auto& g, double roll) { g.markEffectIncPct += roll; }, 15, 20 },
            { "bannerAuraMagnitudeIncPct", kGlobal, "Banner Skills have #% increased Aura Magnitudes",
                { "base.Heroic_Armour" },
                [](auto&, auto& g, double roll) { g.bannerAuraMagnitudeIncPct += roll; }, 12, 20 },
            { "immuneToCurses", kGlobal, "Immune to Curses",
                { "base.Revered_Vestments" }, [](auto&, auto& g, double) { g.immuneToCurses = 1; } },
            { "tailwindOnStealth", kGlobal, "Gain 1 Tailwind when you enter Stealth",
                { "base.Torment_Jacket" }, [](auto&, auto& g, double) { g.tailwindOnStealth += 1; } }
        };

        bool IsFixedLineKey(std::string_view key)
        {
            return std::ranges::contains(kFixedLines, key, &FixedLine::statKey);
        }

        bool ApplyFixedLine(const Gen1ItemLine& line, const Gen1ItemBase& base, Values values,
            LocalModifiers& local, PassiveStatTotals& global)
        {
            // 흑염 석궁의 화염 몫은 이 기본 피해에서만 대조했다.
            if (line.statKey == "local.blackfire" && (base.weapon.physMin != 18 || base.weapon.physMax != 103)) return false;
            for (const auto& fixed : kFixedLines) {
                if (fixed.statKey != line.statKey || fixed.scope != line.scope || fixed.textTemplate != line.textTemplate ||
                    !std::ranges::contains(fixed.baseIds, base.id)) continue;
                const bool rolled = fixed.maxRoll > 0.0;
                if (values.size() != (rolled ? 1u : 0u)) return false;
                const double roll = rolled ? values.front() : 0.0;
                if (rolled && !(roll >= fixed.minRoll && roll <= fixed.maxRoll && roll == std::floor(roll))) return false;
                fixed.apply(local, global, roll);
                return true;
            }
            return false;
        }

        void AppendValue(std::string& result, double value)
        {
            if (value < 0 && result.ends_with('+')) {
                result.pop_back();
            }
            // Shortest fixed notation keeps decimal rolls exact and avoids exponents in parser input.
            std::array<char, 350> number;
            const auto converted = std::to_chars(number.data(), number.data() + number.size(),
                value == 0 ? 0.0 : value, std::chars_format::fixed);
            result.append(number.data(), converted.ptr);
        }

        std::optional<std::string> FormatKoreanLine(std::string_view text, Values values)
        {
            std::string result;
            for (auto open = text.find('{'); open != std::string_view::npos; open = text.find('{')) {
                const auto close = text.find('}', open);
                std::size_t index = values.size();
                if (close != std::string_view::npos) (void)std::from_chars(text.data() + open + 1, text.data() + close, index);
                if (index >= values.size() || !std::isfinite(values[index])) return std::nullopt;
                result.append(text.substr(0, open));
                AppendValue(result, values[index]);
                text.remove_prefix(close + 1);
            }
            if (text.empty() && result.empty()) return std::nullopt;
            result.append(text);
            return result;
        }

        std::optional<std::string> FormatLine(std::string_view text, Values values)
        {
            std::string result;
            for (const auto value : values) {
                const auto placeholder = text.find('#');
                if (placeholder == std::string_view::npos || !std::isfinite(value)) {
                    return std::nullopt;
                }
                result.append(text.substr(0, placeholder));
                text.remove_prefix(placeholder + 1);
                AppendValue(result, value);
            }
            if (text.contains('#')) {
                return std::nullopt;
            }
            result.append(text);
            return result;
        }

        template <class Visitor>
        void VisitLines(std::span<const Gen1ItemLine> lines, std::optional<Values> rolled, Visitor visit)
        {
            const auto expected = std::accumulate(lines.begin(), lines.end(), std::size_t{0},
                [](auto total, const auto& line) { return total + line.ranges.size(); });
            if (rolled && rolled->size() != expected) {
                // The old rolls cannot be mapped reliably after a definition changes shape.
                for (const auto& line : lines) {
                    visit(line, std::nullopt);
                }
                return;
            }

            std::array<double, kMaxGen1AffixValues> implicitMinima;
            for (const auto& line : lines) {
                const auto count = line.ranges.size();
                if (rolled) {
                    visit(line, rolled->first(count));
                    *rolled = rolled->subspan(count);
                } else {
                    std::ranges::transform(line.ranges, implicitMinima.begin(), &Gen1Range::min);
                    visit(line, Values(implicitMinima).first(count));
                }
            }
        }

        double WeaponAverage(const Gen1WeaponCurvePoint* point) noexcept
        {
            return point ? 0.5 * (point->weapon.physMin + point->weapon.physMax) : 0.0;
        }

        // curveAverage: 그 아이템 레벨에서 기록 없는 무기가 따르는 베이스의 평균 피해.
        Gen1EquipmentValues ApplyLocalModifiers(const Gen1EquipmentValues& base, const LocalModifiers& mods, double curveAverage,
            double armourQualityPct)
        {
            const auto increase = [](double value, double pct) { return value * (1.0 + pct / 100.0); };
            Gen1EquipmentValues local;
            const auto defence = [&](double value, double pct) { return PobRound(increase(increase(value, pct), armourQualityPct)); };
            local.armour = defence(base.armour + mods.flatArmour, mods.incArmour);
            local.evasion = defence(base.evasion + mods.flatEvasion, mods.incEvasion);
            local.energyShield = defence(base.energyShield + mods.flatEs, mods.incEs);
            local.blockChance = std::floor(increase(base.blockChance, mods.incBlock));
            if (base.weapon.attackRate > 0) {
                // The client stores unsplit base damage. Floor both channels before adding local affixes.
                const auto phys = [&](double v) { return mods.weapon.blackfire ? std::floor(v * 0.65) : v; };
                const auto fire = [&](double v) { return mods.weapon.blackfire ? std::floor(v * 0.35) : 0.0; };
                local.weapon.physMin = PobRound(increase(phys(base.weapon.physMin) + mods.addedPhysicalMin, mods.incPhysical));
                local.weapon.physMax = PobRound(increase(phys(base.weapon.physMax) + mods.addedPhysicalMax, mods.incPhysical));
                local.weapon.critChance = PobRoundDec(increase(base.weapon.critChance + mods.critChance, mods.incCrit), 2);
                local.weapon.attackRate = PobRoundDec(increase(base.weapon.attackRate, mods.incAttackSpeed), 2);
                local.fire = { PobRound(fire(base.weapon.physMin) + mods.fireMin), PobRound(fire(base.weapon.physMax) + mods.fireMax) };
                local.cold = { PobRound(mods.coldMin), PobRound(mods.coldMax) };
                local.lightning = { PobRound(mods.lightningMin), PobRound(mods.lightningMax) };
                local.weaponLocal = mods.weapon;
                // 스카이림의 무기 피해가 베이스의 몫을 맡는다. 옵션만 그 피해에 대한 비율로 바꾼다.
                // 낮은 베이스에 높은 옵션이 붙어도 폭주하지 않게, 고정 피해는 아이템 레벨에 맞는 베이스보다 작은 값으로 나누지 않는다.
                auto& hit = local.weaponLocal.hit;
                const double innatePhys = phys(base.weapon.physMin) + phys(base.weapon.physMax);
                const double innateFire = fire(base.weapon.physMin) + fire(base.weapon.physMax);
                const double innate = innatePhys + innateFire;
                hit.poePerEngine = std::max(0.5 * innate, curveAverage);
                if (innate > 0.0) {
                    hit.byType[static_cast<std::size_t>(DamageType::Physical)] = innatePhys / innate;
                    hit.byType[static_cast<std::size_t>(DamageType::Fire)] = innateFire / innate;
                }
                hit.AddFlat({ 0.5 * (mods.addedPhysicalMin + mods.addedPhysicalMax), 0.5 * (mods.fireMin + mods.fireMax),
                    0.5 * (mods.coldMin + mods.coldMax), 0.5 * (mods.lightningMin + mods.lightningMax) });
                hit.Increase(0.0, mods.incPhysical);
                hit.speed = increase(1.0, mods.incAttackSpeed);
                hit.critChancePct = increase(base.weapon.critChance + mods.critChance, mods.incCrit) - base.weapon.critChance;
            }
            return local;
        }

        Gen1ItemStats EvaluateItem(const Gen1ItemPack& pack, const Gen1ItemBase& base, std::uint32_t level,
            const Gen1ItemRecord* tracked, const Gen1ArmourScale& scale, Json* payload = nullptr)
        {
            Gen1ItemStats result;
            result.baseId = base.id;
            result.itemLevel = level;
            result.isTracked = tracked != nullptr;
            result.base.armour = base.armour * scale.material;
            result.base.evasion = base.evasion * scale.material;
            result.base.energyShield = base.energyShield * scale.material;
            result.base.blockChance = base.blockChance;
            result.base.weapon = base.weapon;
            result.requirements = base.req;
            result.global.armourMovementPenaltyPct = base.armourMovementPenaltyPct;
            LocalModifiers modifiers;

            const auto visit = [&](const Gen1ItemLine& line, std::optional<Values> values,
                                   const Gen1Affix* affix = nullptr) {
                std::optional<std::string> message;
                bool supported = false;
                if (values && (payload || !line.statKey.empty())) {
                    message = FormatLine(line.textTemplate, *values);
                    if (message && !line.statKey.empty()) {
                        if (IsFixedLineKey(line.statKey)) {
                            supported = !affix && ApplyFixedLine(line, base, *values, modifiers, result.global);
                        } else if (line.scope == Gen1LineScope::Local) {
                            supported = ApplyLocalLine(modifiers, line.statKey, *values);
                        } else if (line.statKey == "item.charmSlots") {
                            // Charm capacity is stored separately by the item record.
                            supported = true;
                        } else if (line.statKey == "additionalPoisonStacks") {
                            // Only the verified fixed item effect is enabled in the 1.0 trial.
                            const double count = values->size() == 1 ? values->front() : 0.0;
                            if (!affix && count > 0.0 && count == std::floor(count) &&
                                line.textTemplate == "Targets can be affected by +# of your Poisons at the same time") {
                                result.global.additionalPoisonStacks += count;
                                supported = true;
                            }
                        } else {
                            supported = PassiveStatParser::ParsePoe2Effect(*message, result.global);
                        }
                    }
                }
                if (payload) {
                    Json row{
                        { "text", message ? *message : line.text },
                        { "scope", line.scope == Gen1LineScope::Local ? "local" : "global" },
                        { "rollable", supported && (!affix || affix->rollable) }
                    };
                    if (const auto korean = values ? FormatKoreanLine(line.textTemplateKo, *values) : std::nullopt) {
                        row["textKo"] = *korean;
                    }
                    if (affix) {
                        row["affixId"] = affix->id;
                        row["type"] = affix->type == Gen1AffixType::Prefix ? "prefix" : "suffix";
                    }
                    (*payload)[affix ? "affixes" : "implicit"].push_back(std::move(row));
                }
            };
            VisitLines(base.implicitLines, tracked ? std::optional{ Values(tracked->implicitValues) } : std::nullopt, visit);
            if (tracked) {
                const auto ratio = pack.Rules().affixRequiredLevelRatio;
                for (const auto& rolled : tracked->affixes) {
                    const auto* affix = pack.FindAffix(rolled.affixId);
                    if (affix) {
                        result.requirements.level = std::max(result.requirements.level,
                            static_cast<std::uint32_t>(std::floor(affix->level * ratio)));
                        VisitLines(affix->lines, Values(rolled.values), [&](const auto& line, auto values) {
                            visit(line, values, affix);
                        });
                    } else if (payload) {
                        (*payload)["affixes"].push_back({
                            { "affixId", rolled.affixId },
                            { "type", rolled.type == Gen1AffixType::Prefix ? "prefix" : "suffix" },
                            { "text", nullptr },
                            { "scope", nullptr },
                            { "rollable", false }
                        });
                    }
                }
            }
            const auto requiredAttribute = [reduction = modifiers.reducedRequirements](std::uint32_t baseValue) {
                if (baseValue == 0) {
                    return std::uint32_t{0};
                }
                // Multiply before dividing so integer reductions stay exact until the last step.
                const double scaled = std::fma(-reduction, baseValue, 100.0 * baseValue) / 100.0;
                if (!(scaled > 0.0)) {
                    return std::uint32_t{0};
                }
                return static_cast<std::uint32_t>(std::min(std::floor(scaled),
                    static_cast<double>(std::numeric_limits<std::uint32_t>::max())));
            };
            result.requirements.strength = requiredAttribute(base.req.strength);
            result.requirements.dexterity = requiredAttribute(base.req.dexterity);
            result.requirements.intelligence = requiredAttribute(base.req.intelligence);
            result.local = ApplyLocalModifiers(result.base, modifiers, WeaponAverage(pack.WeaponAt(base.family, level)),
                scale.qualityPct);
            result.local.weaponLocal.reloadMs = base.reloadMs;
            result.global.allyPresenceArmour = std::floor(result.local.armour * modifiers.allyArmourPct / 100.0);
            return result;
        }
    }

    std::optional<Gen1ItemStats> ComputeGen1ItemStats(const Gen1ItemPack& pack, Gen1EquipmentCategory category,
        std::uint32_t exileLevel, const Gen1ItemRecord* tracked, const Gen1ArmourScale& scale)
    {
        if (tracked) {
            if (!ValidateGen1ItemRecord(*tracked)) {
                return std::nullopt;
            }
            if (const auto* base = pack.FindBase(tracked->baseId)) {
                if (!ValidateGen1ItemAgainstPack(pack, *tracked)) {
                    return std::nullopt;
                }
                auto stats = EvaluateItem(pack, *base, tracked->itemLevel, tracked, scale);
                // 다른 장비의 고정 피해는 유배자의 레벨에 맞춰 붙는다. 낮은 레벨의 무기가 그것을 부풀리지 않게 한다.
                auto& reference = stats.local.weaponLocal.hit.poePerEngine;
                if (reference > 0.0) reference = std::max(reference, WeaponAverage(pack.WeaponAt(base->family, exileLevel)));
                return stats;
            }
            // A saved item whose base is absent still supplies the Skyrim item's curve values.
        }
        const auto* base = SelectEquipmentCurveBase(pack, category, exileLevel);
        if (!base) {
            return std::nullopt;
        }
        return EvaluateItem(pack, *base, exileLevel, nullptr, scale);
    }

    void MergeGen1SocketedJewelStats(const Gen1ItemPack& pack, const PassiveTreeData& tree,
        const PassiveTreeState& state, std::span<const Gen1GearRecord::SocketedJewel> jewels,
        PassiveStatTotals& passives)
    {
        for (const auto& [nodeId, item] : jewels) {
            const auto copies = PassiveTree::JewelEffectCopies(tree, state, nodeId);
            if (!copies || item.itemClass != Gen1ItemClass::Jewel ||
                (copies > 1 && item.rarity == Gen1Rarity::Unique)) {
                continue;
            }
            const auto stats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Jewel, std::nullopt }, item.itemLevel, &item);
            if (stats && stats->isTracked) {
                for (unsigned i = 0; i < copies; ++i) {
                    passives.Merge(stats->global);
                }
            }
        }
    }

    std::optional<std::string> Gen1MeleeWeaponTag(const Gen1ItemPack& pack, std::string_view baseId)
    {
        const auto* base = pack.FindBase(baseId);
        if (!base || (base->family != Gen1ItemFamily::OneHandMelee && base->family != Gen1ItemFamily::TwoHandMelee)) {
            return std::nullopt;
        }
        const auto has = [&](std::string_view tag) { return std::ranges::find(base->tags, tag) != base->tags.end(); };
        const bool twoHand = base->family == Gen1ItemFamily::TwoHandMelee;
        if (has("dagger")) {
            return twoHand ? std::nullopt : std::optional<std::string>("Dagger");
        }
        const std::string_view kind = has("mace") ? "Mace" : has("sword") ? "Sword" : has("axe") ? "Axe" : "";
        if (kind.empty()) {
            return std::nullopt;
        }
        return std::string(twoHand ? "TwoHand" : "OneHand") + std::string(kind);
    }

    void ApplyGen1EquipmentValues(EquippedSlotInput& slot, const Gen1ItemStats& stats,
        const Gen1ItemRecord* tracked)
    {
        if (!stats.isTracked) {
            tracked = nullptr;
        }
        slot.isCrafted = tracked != nullptr;
        slot.rarity = tracked ? static_cast<ItemRarity>(tracked->rarity) : ItemRarity::Normal;
        slot.itemLevel = stats.itemLevel;
        slot.reqLevel = tracked ? stats.requirements.level : 0;
        slot.reqStr = tracked ? stats.requirements.strength : 0;
        slot.reqDex = tracked ? stats.requirements.dexterity : 0;
        slot.reqInt = tracked ? stats.requirements.intelligence : 0;
        const auto& local = stats.local;
        slot.baseArmour = local.armour;
        slot.baseEvasion = local.evasion;
        slot.baseEnergyShield = local.energyShield;
        slot.baseBlockChance = local.blockChance;
        slot.baseWeaponPhysMin = local.weapon.physMin;
        slot.baseWeaponPhysMax = local.weapon.physMax;
        slot.baseWeaponCritChancePct = local.weapon.critChance;
        slot.baseWeaponAttackRate = local.weapon.attackRate;
        slot.stats = {};
        slot.stats.localFlatFireMin = local.fire.min;
        slot.stats.localFlatFireMax = local.fire.max;
        slot.stats.localFlatColdMin = local.cold.min;
        slot.stats.localFlatColdMax = local.cold.max;
        slot.stats.localFlatLightningMin = local.lightning.min;
        slot.stats.localFlatLightningMax = local.lightning.max;
        if (stats.base.weapon.attackRate > 0.0) {
            slot.stats.localIncAttackSpeedPct = (local.weapon.attackRate / stats.base.weapon.attackRate - 1.0) * 100.0;
        }
    }

    namespace
    {
        Json BuildPayload(const Gen1ItemPack& pack, const Gen1ItemBase& base, std::uint32_t level,
            const Gen1ItemRecord* tracked, const Gen1ArmourScale& scale)
        {
            constexpr std::array<std::string_view, 4> rarities{ "normal", "magic", "rare", "unique" };
            const auto rarity = tracked ? tracked->rarity : Gen1Rarity::Normal;
            Json payload{
                { "baseId", base.id },
                { "name", base.nameKo.value_or(base.nameEn) },
                { "rarity", rarities[static_cast<std::size_t>(rarity)] },
                { "itemLevel", level },
                { "implicit", Json::array() },
                { "affixes", Json::array() }
            };
            const auto stats = EvaluateItem(pack, base, level, tracked, scale, &payload);
            const auto req = tracked ? stats.requirements : Gen1Requirements{ .level = 0 };
            payload["requirements"] = {
                { "level", req.level }, { "str", req.strength }, { "dex", req.dexterity }, { "int", req.intelligence }
            };
            if (!tracked) {
                // 화폐를 쓰면 이 베이스로 기록이 생기면서 붙을 요구치. 레벨은 늘 채워져 있어 능력치만 알린다.
                payload["craftRequirements"] = { { "str", stats.requirements.strength },
                    { "dex", stats.requirements.dexterity }, { "int", stats.requirements.intelligence } };
            }
            // 로컬 줄을 적용한 장비 자체 수치(미추적은 레벨 곡선 베이스). 장비 동기화가 쓰는 값과 같다.
            const auto& local = stats.local;
            payload["local"] = {
                { "armour", local.armour },
                { "evasion", local.evasion },
                { "energyShield", local.energyShield },
                { "blockChance", local.blockChance },
                { "weaponPhysMin", local.weapon.physMin },
                { "weaponPhysMax", local.weapon.physMax },
                { "weaponCritChance", local.weapon.critChance },
                { "weaponAttackRate", local.weapon.attackRate },
                { "localFlatFireMin", local.fire.min },
                { "localFlatFireMax", local.fire.max },
                { "localFlatColdMin", local.cold.min },
                { "localFlatColdMax", local.cold.max },
                { "localFlatLightningMin", local.lightning.min },
                { "localFlatLightningMax", local.lightning.max },
                { "critDamageBonusPct", local.weaponLocal.critDamageBonusPct },
                { "weaponDamageMult", local.weaponLocal.hit.Damage() }  // 스카이림 무기 피해에 곱하는 배율(결정 554)
            };
            if (base.armour > 0 || base.evasion > 0 || base.energyShield > 0) {
                payload["armourScale"] = { { "material", scale.material }, { "qualityPct", scale.qualityPct } };
            }
            return payload;
        }
    }

    std::optional<Json> BuildGen1EquipmentPayload(const Gen1ItemPack& pack, const Gen1ItemRecord& item,
        const Gen1ArmourScale& scale)
    {
        if (!ValidateGen1ItemRecord(item) ||
            !ValidateGen1ItemAgainstPack(pack, item)) {
            return std::nullopt;
        }
        return BuildPayload(pack, *pack.FindBase(item.baseId), item.itemLevel, &item, scale);
    }

    std::optional<Json> BuildGen1EquipmentPayload(
        const Gen1ItemPack& pack, Gen1EquipmentCategory category, std::uint32_t exileLevel, const Gen1ArmourScale& scale)
    {
        const auto* base = SelectEquipmentCurveBase(pack, category, exileLevel);
        if (!base) {
            return std::nullopt;
        }
        return BuildPayload(pack, *base, exileLevel, nullptr, scale);
    }
}
