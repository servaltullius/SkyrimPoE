#include "core/EquipmentPassives.h"
#include "core/DataPack.h"
#include "core/PassiveStatParser.h"
#include "core/Types.h"

namespace SkyrimPoE::Core
{
    unsigned SupportColours::Dominant() const noexcept
    {
        if (red > green && red > blue) return 1;
        if (green > red && green > blue) return 2;
        if (blue > red && blue > green) return 3;
        return 0;
    }

    SupportColours CountSupportColours(const GemInstance& gem, const DataPack& pack) noexcept
    {
        SupportColours result;
        // 메타의 자식 주문은 보조가 아니다. 그 주문에 연결된 보조만 한 번 더 센다.
        const auto count = [&](const GemInstance& socket) {
            const auto* def = pack.FindGem(socket.gemId, 1);
            if (!def || !def->isSupport) return false;
            if (def->color == 1) ++result.red;
            else if (def->color == 2) ++result.green;
            else if (def->color == 3) ++result.blue;
            return true;
        };
        for (const auto& socket : gem.socketedGems) {
            if (!count(socket)) for (const auto& child : socket.socketedGems) count(child);
        }
        return result;
    }

    SupportColours CountSupportColours(const SkillSlot& slot, const DataPack& pack) noexcept
    {
        return slot.occupied ? CountSupportColours(slot.gem, pack) : SupportColours{};
    }

    namespace
    {
        struct Rule
        {
            std::string_view line;
            double EquipmentPassives::*field;
            double value;
            const char* name;
        };
        // Exact development-pack lines only. Avoid enabling unrelated nodes with a similar prefix.
        constexpr Rule rules[]{
            { "+1 to spirit for every 8 item energy shield on equipped body armour", &EquipmentPassives::bodyEsPerSpirit, 8.0, "equipment.bodyEsPerSpirit" },
            { "+1 to spirit for every 20 evasion rating on equipped body armour", &EquipmentPassives::bodyEvasionPerSpirit, 20.0, "equipment.bodyEvasionPerSpirit" },
            { "cannot gain spirit from equipment", &EquipmentPassives::noEquipmentSpirit, 1.0, "equipment.noEquipmentSpirit" },
            { "you have arcane surge", &EquipmentPassives::alwaysArcaneSurge, 1.0, "equipment.alwaysArcaneSurge" },
            { "+30% to critical damage bonus with two handed melee weapons", &EquipmentPassives::twoHandCritBonusPct, 30.0, "equipment.twoHandCritBonusPct" },
            { "your aura buffs do not affect allies", &EquipmentPassives::noAllyAuras, 1.0, "equipment.noAllyAuras" },
            { "persistent buffs have 50% less reservation", &EquipmentPassives::persistentReservationLessPct, 50.0, "equipment.persistentReservationLessPct" },
            { "increases and reductions to companion damage also apply to you", &EquipmentPassives::copyCompanionDamage, 1.0, "equipment.copyCompanionDamage" },
            { "+40 to spirit for each of your empty charm slots", &EquipmentPassives::spiritPerEmptyCharm, 40.0, "equipment.spiritPerEmptyCharm" },
            { "+1 to maximum energy shield per 8 item armour on equipped helmet", &EquipmentPassives::helmetArmourPerEs, 8.0, "equipment.helmetArmourPerEs" },
            { "+1 to level of all cold skills", &EquipmentPassives::coldLevels, 1.0, "equipment.coldLevels" },
            { "10% chance when a charm is used to use another charm without consuming charges", &EquipmentPassives::anotherCharmChancePct, 10.0, "equipment.anotherCharmChancePct" },
            { "gain 35% base chance to block from equipped shield instead of the shield's value", &EquipmentPassives::shieldBaseBlockPct, 35.0, "equipment.shieldBaseBlockPct" },
            { "50% more armour from equipped body armour", &EquipmentPassives::bodyArmourMorePct, 50.0, "equipment.bodyArmourMorePct" },
            { "4% increased attack damage per 75 item armour and evasion on equipped shield", &EquipmentPassives::shieldDamagePer75Pct, 4.0, "equipment.shieldDamagePer75Pct" },
            { "gain additional maximum life equal to 100% of the item energy shield on equipped body armour", &EquipmentPassives::lifeFromBodyEsPct, 100.0, "equipment.lifeFromBodyEsPct" },
            { "+1% to all maximum elemental resistances if you have at least 5 red, green and blue support gems socketed", &EquipmentPassives::balancedResistancePct, 1.0, "equipment.balancedResistancePct" },
            { "5% increased maximum life if you have at least 10 red support gems socketed", &EquipmentPassives::redLifePct, 5.0, "equipment.redLifePct" },
            { "5% increased maximum mana if you have at least 10 blue support gems socketed", &EquipmentPassives::blueManaPct, 5.0, "equipment.blueManaPct" },
            { "5% increased movement speed if you have at least 10 green support gems socketed", &EquipmentPassives::greenMovementPct, 5.0, "equipment.greenMovementPct" },
            { "regenerate mana equal to 6% of maximum life per second", &EquipmentPassives::manaFromLifePct, 6.0, "equipment.manaFromLifePct" },
            { "+1 to maximum energy shield per 12 item evasion on equipped body armour", &EquipmentPassives::bodyEvasionPerEs, 12.0, "equipment.bodyEvasionPerEs" },
            { "+1% to maximum cold resistance per 3 blue support gems socketed", &EquipmentPassives::coldResPerThree, 1.0, "equipment.coldResPerThree" },
            { "+1% to maximum fire resistance per 3 red support gems socketed", &EquipmentPassives::fireResPerThree, 1.0, "equipment.fireResPerThree" },
            { "+1% to maximum lightning resistance per 3 green support gems socketed", &EquipmentPassives::lightningResPerThree, 1.0, "equipment.lightningResPerThree" },
            { "1% increased damage per 1% chance to block", &EquipmentPassives::damagePerBlockPct, 1.0, "equipment.damagePerBlockPct" },
            { "modifiers to maximum fire resistance also grant maximum cold and lightning resistance", &EquipmentPassives::copyMaxFireResistance, 1.0, "equipment.copyMaxFireResistance" },
            { "+1 to evasion rating per 1 item armour on equipped gloves", &EquipmentPassives::gloveArmourPerEvasion, 1.0, "equipment.gloveArmourPerEvasion" },
            { "attribute requirements of gems can be satisified by your highest attribute", &EquipmentPassives::highestGemAttribute, 1.0, "equipment.highestGemAttribute" },
            { "+1 to evasion rating per 1 item energy shield on equipped helmet", &EquipmentPassives::helmetEsPerEvasion, 1.0, "equipment.helmetEsPerEvasion" },
            { "skills deal 20% increased damage per connected red support gem", &EquipmentPassives::damagePerRedPct, 20.0, "equipment.damagePerRedPct" },
            { "skills have 6% increased skill speed per connected green support gem", &EquipmentPassives::speedPerGreenPct, 6.0, "equipment.speedPerGreenPct" },
            { "skills have 20% increased critical hit chance per connected blue support gem", &EquipmentPassives::critPerBluePct, 20.0, "equipment.critPerBluePct" },
            { "modifiers to fire resistance also grant cold and lightning resistance at 50% of their value", &EquipmentPassives::copyFireResistancePct, 50.0, "equipment.copyFireResistancePct" },
            { "+1 to level of all chaos skills", &EquipmentPassives::chaosLevels, 1.0, "equipment.chaosLevels" },
            { "evasion rating from equipped helmet, gloves and boots is doubled", &EquipmentPassives::doubleSmallEvasion, 1.0, "equipment.doubleSmallEvasion" },
            { "evasion rating from equipped body armour is halved", &EquipmentPassives::halfBodyEvasion, 1.0, "equipment.halfBodyEvasion" },
            { "physical damage reduction from armour is based on your combined armour and evasion rating", &EquipmentPassives::armourUsesEvasion, 1.0, "equipment.armourUsesEvasion" },
            { "25% less evasion rating", &EquipmentPassives::lessEvasionPct, 25.0, "equipment.lessEvasionPct" },
        };
    }

    void EquipmentPassives::Merge(const EquipmentPassives& source)
    {
        sharedFireResist += source.sharedFireResist;
        sharedMaxFireResist += source.sharedMaxFireResist;
        for (const auto& rule : rules) this->*rule.field += source.*rule.field;
    }

    void EquipmentPassives::Describe(std::map<std::string, double>& result) const
    {
        for (const auto& rule : rules) {
            const double value = this->*rule.field;
            if (value != 0.0) result.emplace(rule.name, value);
        }
    }

    bool ParseEquipmentPassive(std::string_view line, PassiveStatTotals& out, bool)
    {
        for (const auto& rule : rules) {
            if (line == rule.line) {
                out.equipment.*rule.field += rule.value;
                return true;
            }
        }
        if (line == "aura skills have 14% increased magnitudes") {
            out.auraMagnitudeIncPct += 14.0;
            return true;
        }
        // Selection and exclusivity are enforced by PassiveTree, not by a stat bonus on the hub.
        return line == "choose a culture from which to learn and unlock passive benefits" ||
            line == "attribute passive skills can instead grant 5% increased damage" ||
            line == "attribute passive skills can instead grant 5% increased armour, evasion and energy shield" ||
            line == "attribute passive skills can instead grant 5% increased cost efficiency";
    }
}
