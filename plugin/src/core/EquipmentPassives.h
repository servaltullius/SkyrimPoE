#pragma once

#include <map>
#include <string>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct PassiveStatTotals;
    struct SkillSlot;
    struct GemInstance;
    class DataPack;

    struct SupportColours
    {
        unsigned red{}, green{}, blue{};
        [[nodiscard]] unsigned Dominant() const noexcept;
    };

    [[nodiscard]] SupportColours CountSupportColours(const SkillSlot& slot, const DataPack& pack) noexcept;
    [[nodiscard]] SupportColours CountSupportColours(const GemInstance& gem, const DataPack& pack) noexcept;

    struct EquipmentPassives
    {
        double bodyEsPerSpirit = 0.0;
        double bodyEvasionPerSpirit = 0.0;
        double noEquipmentSpirit = 0.0;
        double alwaysArcaneSurge = 0.0;
        double twoHandCritBonusPct = 0.0;
        double noAllyAuras = 0.0;
        double persistentReservationLessPct = 0.0;
        double copyCompanionDamage = 0.0;
        double spiritPerEmptyCharm = 0.0;
        double helmetArmourPerEs = 0.0;
        double coldLevels = 0.0;
        double anotherCharmChancePct = 0.0;
        double shieldBaseBlockPct = 0.0;
        double bodyArmourMorePct = 0.0;
        double shieldDamagePer75Pct = 0.0;
        double lifeFromBodyEsPct = 0.0;
        double balancedResistancePct = 0.0;
        double redLifePct = 0.0;
        double blueManaPct = 0.0;
        double greenMovementPct = 0.0;
        double manaFromLifePct = 0.0;
        double bodyEvasionPerEs = 0.0;
        double coldResPerThree = 0.0;
        double fireResPerThree = 0.0;
        double lightningResPerThree = 0.0;
        double damagePerBlockPct = 0.0;
        double copyMaxFireResistance = 0.0;
        double gloveArmourPerEvasion = 0.0;
        double highestGemAttribute = 0.0;
        double helmetEsPerEvasion = 0.0;
        double damagePerRedPct = 0.0;
        double speedPerGreenPct = 0.0;
        double critPerBluePct = 0.0;
        double copyFireResistancePct = 0.0;
        double chaosLevels = 0.0;
        double doubleSmallEvasion = 0.0;
        double halfBodyEvasion = 0.0;
        double armourUsesEvasion = 0.0;
        double lessEvasionPct = 0.0;

        double sharedFireResist = 0.0;
        double sharedMaxFireResist = 0.0;

        void Merge(const EquipmentPassives& source);
        void Describe(std::map<std::string, double>& result) const;
    };

    bool ParseEquipmentPassive(std::string_view line, PassiveStatTotals& out, bool keystone);
}
