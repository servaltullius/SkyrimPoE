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

        Gen1EquipmentValues ApplyLocalModifiers(const Gen1EquipmentValues& base, const LocalModifiers& mods)
        {
            const auto increase = [](double value, double pct) { return value * (1.0 + pct / 100.0); };
            Gen1EquipmentValues local;
            local.armour = PobRound(increase(base.armour + mods.flatArmour, mods.incArmour));
            local.evasion = PobRound(increase(base.evasion + mods.flatEvasion, mods.incEvasion));
            local.energyShield = PobRound(increase(base.energyShield + mods.flatEs, mods.incEs));
            local.blockChance = std::floor(increase(base.blockChance, mods.incBlock));
            if (base.weapon.attackRate > 0) {
                local.weapon.physMin = PobRound(increase(base.weapon.physMin + mods.addedPhysicalMin, mods.incPhysical));
                local.weapon.physMax = PobRound(increase(base.weapon.physMax + mods.addedPhysicalMax, mods.incPhysical));
                local.weapon.critChance = PobRoundDec(base.weapon.critChance + mods.critChance, 2);
                local.weapon.attackRate = PobRoundDec(increase(base.weapon.attackRate, mods.incAttackSpeed), 2);
                local.fire = { PobRound(mods.fireMin), PobRound(mods.fireMax) };
                local.cold = { PobRound(mods.coldMin), PobRound(mods.coldMax) };
                local.lightning = { PobRound(mods.lightningMin), PobRound(mods.lightningMax) };
                local.weaponLocal = mods.weapon;
            }
            return local;
        }

        Gen1ItemStats EvaluateItem(const Gen1ItemPack& pack, const Gen1ItemBase& base, std::uint32_t level,
            const Gen1ItemRecord* tracked, Json* payload = nullptr)
        {
            Gen1ItemStats result;
            result.baseId = base.id;
            result.itemLevel = level;
            result.isTracked = tracked != nullptr;
            result.base.armour = base.armour;
            result.base.evasion = base.evasion;
            result.base.energyShield = base.energyShield;
            result.base.blockChance = base.blockChance;
            result.base.weapon = base.weapon;
            result.requirements = base.req;
            LocalModifiers modifiers;

            const auto visit = [&](const Gen1ItemLine& line, std::optional<Values> values,
                                   const Gen1Affix* affix = nullptr) {
                std::optional<std::string> message;
                bool supported = false;
                if (values && (payload || !line.statKey.empty())) {
                    message = FormatLine(line.textTemplate, *values);
                    if (message && !line.statKey.empty()) {
                        if (line.scope == Gen1LineScope::Local) {
                            supported = ApplyLocalLine(modifiers, line.statKey, *values);
                        } else if (line.statKey == "item.charmSlots") {
                            // Charm capacity is stored separately by the item record.
                            supported = true;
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
            result.local = ApplyLocalModifiers(result.base, modifiers);
            return result;
        }
    }

    std::optional<Gen1ItemStats> ComputeGen1ItemStats(const Gen1ItemPack& pack, Gen1EquipmentCategory category,
        std::uint32_t exileLevel, const Gen1ItemRecord* tracked)
    {
        if (tracked) {
            if (!ValidateGen1ItemRecord(*tracked)) {
                return std::nullopt;
            }
            if (const auto* base = pack.FindBase(tracked->baseId)) {
                if (!ValidateGen1ItemAgainstPack(pack, *tracked)) {
                    return std::nullopt;
                }
                return EvaluateItem(pack, *base, tracked->itemLevel, tracked);
            }
            // A saved item whose base is absent still supplies the Skyrim item's curve values.
        }
        const auto* base = SelectEquipmentCurveBase(pack, category, exileLevel);
        if (!base) {
            return std::nullopt;
        }
        return EvaluateItem(pack, *base, exileLevel, nullptr);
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
            const Gen1ItemRecord* tracked)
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
            const auto stats = EvaluateItem(pack, base, level, tracked, &payload);
            const auto req = tracked ? stats.requirements : Gen1Requirements{ .level = 0 };
            payload["requirements"] = {
                { "level", req.level }, { "str", req.strength }, { "dex", req.dexterity }, { "int", req.intelligence }
            };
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
                { "critDamageBonusPct", local.weaponLocal.critDamageBonusPct }
            };
            return payload;
        }
    }

    std::optional<Json> BuildGen1EquipmentPayload(const Gen1ItemPack& pack, const Gen1ItemRecord& item)
    {
        if (!ValidateGen1ItemRecord(item) ||
            !ValidateGen1ItemAgainstPack(pack, item)) {
            return std::nullopt;
        }
        return BuildPayload(pack, *pack.FindBase(item.baseId), item.itemLevel, &item);
    }

    std::optional<Json> BuildGen1EquipmentPayload(
        const Gen1ItemPack& pack, Gen1EquipmentCategory category, std::uint32_t exileLevel)
    {
        const auto* base = SelectEquipmentCurveBase(pack, category, exileLevel);
        if (!base) {
            return std::nullopt;
        }
        return BuildPayload(pack, *base, exileLevel, nullptr);
    }
}
