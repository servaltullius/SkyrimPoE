#include "core/PassiveStatParser.h"
#include "core/PassiveTree.h"
#include "core/PassiveBatch.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <format>
#include <string>
#include <type_traits>

namespace SkyrimPoE::Core
{
    namespace
    {
        std::string ToLowerAscii(std::string_view sv)
        {
            std::string out(sv);
            std::transform(out.begin(), out.end(), out.begin(),
                [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return out;
        }

        std::string_view Trim(std::string_view sv)
        {
            constexpr std::string_view ws = " \t\r\n";
            const auto b = sv.find_first_not_of(ws);
            if (b == std::string_view::npos) return {};
            const auto e = sv.find_last_not_of(ws);
            return sv.substr(b, e - b + 1);
        }

        // 선두 숫자(부호 포함) 파싱 후 나머지 꼬리 문자열 반환
        bool ParseLeadingNumber(std::string_view text, double& valueOut, bool& hasPercentOut, std::string_view& restOut)
        {
            text = Trim(text);
            if (text.empty()) {
                return false;
            }
            std::size_t idx = 0;
            bool neg = false;
            if (text[idx] == '+') {
                ++idx;
            } else if (text[idx] == '-') {
                neg = true;
                ++idx;
            }
            const std::size_t numStart = idx;
            bool sawDigit = false;
            bool sawDot = false;
            while (idx < text.size()) {
                const char c = text[idx];
                if (std::isdigit(static_cast<unsigned char>(c))) {
                    sawDigit = true;
                    ++idx;
                } else if (c == '.' && !sawDot) {
                    sawDot = true;
                    ++idx;
                } else {
                    break;
                }
            }
            if (!sawDigit) {
                return false;
            }
            double val = 0.0;
            const auto [ptr, ec] = std::from_chars(text.data() + numStart, text.data() + idx, val);
            if (ec != std::errc{} || !std::isfinite(val)) {
                return false;
            }
            if (neg) {
                val = -val;
            }
            bool hasPct = false;
            if (idx < text.size() && text[idx] == '%') {
                hasPct = true;
                ++idx;
            }
            valueOut = val;
            hasPercentOut = hasPct;
            restOut = Trim(text.substr(idx));
            return true;
        }

        bool ContainsAnyConditionQualifier(std::string_view low)
        {
            // 무기/방패/조건부 한정이 붙은 줄 중 3단계 단순 전역 합산에 넣으면 과적용되는 항목을 보수적으로 분리
            return low.find("minion") != std::string_view::npos ||
                low.find("totem") != std::string_view::npos ||
                low.find("trap") != std::string_view::npos ||
                low.find("mine") != std::string_view::npos ||
                low.find("flask") != std::string_view::npos ||
                low.find("brand") != std::string_view::npos ||
                low.find("warcry") != std::string_view::npos ||
                low.find("bow") != std::string_view::npos ||
                low.find("wand") != std::string_view::npos ||
                low.find("claw") != std::string_view::npos ||
                low.find("dagger") != std::string_view::npos ||
                low.find("staff") != std::string_view::npos ||
                low.find("staves") != std::string_view::npos ||
                low.find("ailment") != std::string_view::npos ||
                low.find("damage over time") != std::string_view::npos ||
                low.find("projectile") != std::string_view::npos ||
                low.find("per ") != std::string_view::npos ||
                low.find("recently") != std::string_view::npos ||
                low.find("while holding a shield") != std::string_view::npos ||
                low.find("while dual wielding") != std::string_view::npos ||
                low.find("with shields") != std::string_view::npos ||
                low.find("from equipped") != std::string_view::npos ||
                low.find("on full life") != std::string_view::npos ||
                low.find("against ") != std::string_view::npos ||
                low.find("enemies") != std::string_view::npos ||
                low.find("allies") != std::string_view::npos;
        }
    }

    bool PassiveStatParser::ParseLine(std::string_view statLine, PassiveStatTotals& out)
    {
        const auto trimmed = Trim(statLine);
        if (trimmed.empty()) {
            return false;
        }
        const std::string low = ToLowerAscii(trimmed);

        // ---- 1. 핵심 키스톤 문구 정확 매칭 ----
        if (low == "removes all mana" || low == "skills cost life instead of mana") {
            out.bloodMagic = true;
            return true;
        }
        if (low == "skills reserve life instead of mana") {
            out.bloodMagic = true;
            return true;
        }
        if (low == "maximum life becomes 1, immune to chaos damage") {
            out.chaosInoculation = true;
            return true;
        }
        if (low == "your hits can't be evaded") {
            // PoE 3.30 트리에서 "Your hits can't be Evaded"는 Resolute Technique(31961) 전용 문구.
            // "Never deal Critical Strikes" 단독 매칭을 피함으로써 Precise Technique(63620) 패널티 단독 오적용 방지.
            out.resoluteTechnique = true;
            return true;
        }
        if (low == "never deal critical strikes") {
            return false;
        }
        if (low.find("converts all evasion rating to armour") != std::string::npos) {
            out.ironReflexes = true;
            return true;
        }
        if (low == "cannot evade enemy attacks") {
            out.cannotEvade = true;
            return true;
        }
        if (low == "cannot be stunned") {
            out.unwaveringStance = true;
            return true;
        }
        if (low.find("modifiers to chance to suppress spell damage instead apply to chance to dodge spell hits") != std::string::npos ||
            low == "maximum chance to dodge spell hits is 75%") {
            out.acrobatics = true;
            return true;
        }
        if (low == "your critical strikes do not deal extra damage") {
            out.elementalOverload = true;
            return true;
        }
        if (low == "30% more spell damage when on low life") {
            out.painAttunement = true;
            return true;
        }
        if (low == "strength's damage bonus applies to all spell damage as well") {
            out.ironWill = true;
            return true;
        }

        // PoE 3.30 비선두 수치 문구: "Prevent +N% of Suppressed Spell Damage" (조건부 꼬리 제외)
        if (low.starts_with("prevent ")) {
            double pVal = 0.0;
            bool pPct = false;
            std::string_view pRest;
            if (ParseLeadingNumber(std::string_view(low).substr(8), pVal, pPct, pRest) &&
                pPct && pRest == "of suppressed spell damage") {
                out.spellSuppressionPrevent += pVal;
                return true;
            }
        }

        // 재검수 R-1: PoE 3.30 트리의 공격 한정 상태이상 문구는 숫자 앞에 "Attacks have"가 붙는다.
        // ("Attacks have N% chance to cause Bleeding" 12줄(15% 9, 10% 3), "Attacks have N% chance to Ignite" 7줄)
        if (low.starts_with("attacks have ")) {
            double aVal = 0.0;
            bool aPct = false;
            std::string_view aRest;
            if (ParseLeadingNumber(std::string_view(low).substr(13), aVal, aPct, aRest) && aPct) {
                if (aRest == "chance to cause bleeding") {
                    out.attackBleedChancePct += aVal;
                    return true;
                }
                if (aRest == "chance to ignite") {
                    out.attackIgniteChancePct += aVal;
                    return true;
                }
            }
            return false;
        }

        // ---- 2. 선두 수치 기반 스탯 파싱 ----
        double val = 0.0;
        bool pct = false;
        std::string_view rest;
        if (!ParseLeadingNumber(low, val, pct, rest)) {
            return false;
        }

        // Mind Over Matter (수치 기반 키스톤)
        if (pct && rest == "of damage is taken from mana before life") {
            out.mindOverMatterRatio = std::clamp(out.mindOverMatterRatio + val / 100.0, 0.0, 1.0);
            return true;
        }

        // Blood Magic 10% more maximum Life
        if (pct && rest == "more maximum life") {
            out.moreLifeMult *= std::max(0.0, 1.0 + val / 100.0);
            return true;
        }
        if (pct && rest == "more maximum mana") {
            out.moreManaMult *= std::max(0.0, 1.0 + val / 100.0);
            return true;
        }

        // 조건부·타 시스템 한정 줄은 오적용 방지를 위해 여기서 스킵
        if (ContainsAnyConditionQualifier(rest)) {
            return false;
        }

        // ---- 2a. 고정 수치 (pct == false) ----
        if (!pct) {
            if (rest == "to strength") { out.flatStr += val; return true; }
            if (rest == "to dexterity") { out.flatDex += val; return true; }
            if (rest == "to intelligence") { out.flatInt += val; return true; }
            if (rest == "to strength and dexterity") { out.flatStr += val; out.flatDex += val; return true; }
            if (rest == "to strength and intelligence") { out.flatStr += val; out.flatInt += val; return true; }
            if (rest == "to dexterity and intelligence") { out.flatDex += val; out.flatInt += val; return true; }
            if (rest == "to all attributes") { out.flatStr += val; out.flatDex += val; out.flatInt += val; return true; }

            if (rest == "to maximum life") { out.flatLife += val; return true; }
            if (rest == "to maximum mana") { out.flatMana += val; return true; }
            if (rest == "to maximum energy shield") { out.flatEnergyShield += val; return true; }
            if (rest == "to armour") { out.flatArmour += val; return true; }
            if (rest == "to evasion rating") { out.flatEvasion += val; return true; }
            if (rest == "to armour and evasion rating" || rest == "to evasion rating and armour") {
                out.flatArmour += val; out.flatEvasion += val; return true;
            }

            if (rest == "to maximum endurance charges") { out.maxEnduranceBonus += static_cast<std::int32_t>(std::llround(val)); return true; }
            if (rest == "to maximum frenzy charges") { out.maxFrenzyBonus += static_cast<std::int32_t>(std::llround(val)); return true; }
            if (rest == "to maximum power charges") { out.maxPowerBonus += static_cast<std::int32_t>(std::llround(val)); return true; }
            return false;
        }

        // ---- 2b. 퍼센트 수치 (pct == true) ----
        // 능력치 증가
        if (rest == "increased strength") { out.incStrPct += val; return true; }
        if (rest == "increased dexterity") { out.incDexPct += val; return true; }
        if (rest == "increased intelligence") { out.incIntPct += val; return true; }
        if (rest == "increased attributes") { out.incStrPct += val; out.incDexPct += val; out.incIntPct += val; return true; }

        // 풀 & ES 재충전
        if (rest == "increased maximum life") { out.incLifePct += val; return true; }
        if (rest == "reduced maximum life") { out.incLifePct -= val; return true; }
        if (rest == "increased maximum mana") { out.incManaPct += val; return true; }
        if (rest == "reduced maximum mana") { out.incManaPct -= val; return true; }
        if (rest == "increased maximum energy shield") { out.incEnergyShieldPct += val; return true; }
        if (rest == "increased energy shield recharge rate") { out.incEsRechargeRatePct += val; return true; }
        if (rest == "faster start of energy shield recharge") { out.fasterEsRechargeStartPct += val; return true; }

        // 방어·회피
        if (rest == "increased armour") { out.incArmourPct += val; return true; }
        if (rest == "increased evasion rating") { out.incEvasionPct += val; return true; }
        if (rest == "increased evasion rating and armour" || rest == "increased armour and evasion rating" ||
            rest == "increased armour and evasion") {
            out.incArmourAndEvasionPct += val; return true;
        }
        if (rest == "increased armour and energy shield" || rest == "increased armour and maximum energy shield") {
            out.incArmourPct += val; out.incEnergyShieldPct += val; return true;
        }
        if (rest == "increased evasion rating and energy shield" || rest == "increased evasion rating and maximum energy shield") {
            out.incEvasionPct += val; out.incEnergyShieldPct += val; return true;
        }
        if (rest == "increased global defences") {
            out.incArmourAndEvasionPct += val; out.incEnergyShieldPct += val; return true;
        }
        if (rest == "additional physical damage reduction") { out.physDamageReduction += val; return true; }

        // 저항 및 최대 저항 상한
        if (rest == "to fire resistance") { out.fireResist += val; return true; }
        if (rest == "to cold resistance") { out.coldResist += val; return true; }
        if (rest == "to lightning resistance") { out.lightningResist += val; return true; }
        if (rest == "to chaos resistance") { out.chaosResist += val; return true; }
        if (rest == "to fire and cold resistances") { out.equipment.sharedFireResist += val; out.fireResist += val; out.coldResist += val; return true; }
        if (rest == "to fire and lightning resistances") { out.equipment.sharedFireResist += val; out.fireResist += val; out.lightningResist += val; return true; }
        if (rest == "to cold and lightning resistances") { out.coldResist += val; out.lightningResist += val; return true; }
        if (rest == "to all elemental resistances") {
            out.equipment.sharedFireResist += val;
            out.fireResist += val; out.coldResist += val; out.lightningResist += val; return true;
        }
        if (rest == "to maximum fire resistance") { out.maxFireResistBonus += val; return true; }
        if (rest == "to maximum cold resistance") { out.maxColdResistBonus += val; return true; }
        if (rest == "to maximum lightning resistance") { out.maxLightningResistBonus += val; return true; }
        if (rest == "to maximum chaos resistance") { out.maxChaosResistBonus += val; return true; }
        if (rest == "to maximum all elemental resistances" || rest == "to all maximum elemental resistances") {
            out.equipment.sharedMaxFireResist += val;
            out.maxFireResistBonus += val; out.maxColdResistBonus += val; out.maxLightningResistBonus += val; return true;
        }

        // 막기·주문 억제
        if (rest == "chance to block attack damage") { out.attackBlockChance += val; return true; }
        if (rest == "chance to block spell damage") { out.spellBlockChance += val; return true; }
        if (rest == "to maximum chance to block attack damage") { out.attackBlockMaxBonusPct += val; return true; }
        if (rest == "to maximum chance to block spell damage") { out.spellBlockMaxBonusPct += val; return true; }
        if (rest == "chance to suppress spell damage") { out.spellSuppressionChance += val; return true; }
        if (rest == "to amount of suppressed spell damage prevented") { out.spellSuppressionPrevent += val; return true; }

        // 피해 증가
        if (rest == "increased damage") { out.incGlobalDamagePct += val; return true; }
        if (rest == "increased physical damage") { out.incPhysicalDamagePct += val; return true; }
        if (rest == "increased melee damage") { out.incMeleeDamagePct += val; return true; }
        if (rest == "increased melee physical damage") { out.incMeleePhysicalDamagePct += val; return true; }
        if (rest == "increased attack damage") { out.incAttackDamagePct += val; return true; }
        if (rest == "increased physical attack damage" || rest == "increased attack physical damage") {
            out.incPhysicalAttackDamagePct += val; return true;
        }
        if (rest == "increased elemental damage") { out.incElementalDamagePct += val; return true; }
        if (rest == "increased elemental damage with attack skills") { out.incElementalAttackDamagePct += val; return true; }
        if (rest == "increased fire damage") { out.incFireDamagePct += val; return true; }
        if (rest == "increased cold damage") { out.incColdDamagePct += val; return true; }
        if (rest == "increased lightning damage") { out.incLightningDamagePct += val; return true; }
        if (rest == "increased chaos damage") { out.incChaosDamagePct += val; return true; }
        if (rest == "increased spell damage") { out.incSpellDamagePct += val; return true; }
        if (rest == "more spell damage") { out.spellDamageMorePct += val; return true; }
        if (rest == "increased area damage") { out.incAreaDamagePct += val; return true; }

        // 속도
        if (rest == "increased attack speed") { out.incAttackSpeedPct += val; return true; }
        if (rest == "reduced attack speed") { out.incAttackSpeedPct -= val; return true; }
        if (rest == "increased melee attack speed") { out.incMeleeAttackSpeedPct += val; return true; }
        if (rest == "increased cast speed") { out.incCastSpeedPct += val; return true; }
        if (rest == "increased attack and cast speed") { out.incAttackSpeedPct += val; out.incCastSpeedPct += val; return true; }

        // 치명타
        if (rest == "increased critical strike chance" || rest == "increased global critical strike chance") {
            out.incGlobalCritChancePct += val; return true;
        }
        if (rest == "increased critical strike chance for attacks") { out.incAttackCritChancePct += val; return true; }
        if (rest == "increased melee critical strike chance") { out.incMeleeCritChancePct += val; return true; }
        if (rest == "increased critical strike chance for spells" || rest == "increased spell critical strike chance") {
            out.incSpellCritChancePct += val; return true;
        }
        if (rest == "to critical strike multiplier" || rest == "to global critical strike multiplier") {
            out.globalCritMultiplierPct += val; return true;
        }
        if (rest == "to melee critical strike multiplier" || rest == "to critical strike multiplier for melee") {
            out.meleeCritMultiplierPct += val; return true;
        }
        if (rest == "to critical strike multiplier for spells" || rest == "to spell critical strike multiplier" ||
            rest == "to critical strike multiplier for spell damage") {
            out.spellCritMultiplierPct += val; return true;
        }

        // 범위 & 비용 (PoE 3.30 Cost Efficiency 포함)
        if (rest == "increased area of effect") { out.incAreaOfEffectPct += val; return true; }
        if (rest == "reduced mana cost of skills") { out.reducedManaCostPct += val; return true; }
        if (rest == "increased mana cost of skills") { out.reducedManaCostPct -= val; return true; }
        if (rest == "increased mana cost efficiency" || rest == "increased cost efficiency") {
            out.costEfficiencyPct += val; return true;
        }
        if (rest == "increased cost efficiency of attacks") {
            out.attackCostEfficiencyPct += val; return true;
        }
        if (rest == "increased mana cost efficiency of spells") {
            out.spellCostEfficiencyPct += val; return true;
        }

        // 5단계(N-1): 상태이상 유발 확률 (PoB 3.30 원문 패턴)
        if (rest == "chance to ignite") { out.igniteChancePct += val; return true; }
        if (rest == "chance to freeze") { out.freezeChancePct += val; return true; }
        if (rest == "chance to shock") { out.shockChancePct += val; return true; }
        if (rest == "chance to freeze, shock and ignite") {
            out.freezeChancePct += val;
            out.shockChancePct += val;
            out.igniteChancePct += val;
            return true;
        }
        if (rest == "chance to cause bleeding with attacks") {
            out.attackBleedChancePct += val; return true;
        }
        if (rest == "chance to cause bleeding" || rest == "chance to bleed") {
            out.bleedChancePct += val; return true;
        }
        if (rest == "chance to poison on hit" || rest == "chance to poison") {
            out.poisonChancePct += val; return true;
        }
        if (rest == "chance to poison on hit with attacks") {
            out.attackPoisonChancePct += val; return true;
        }
        if (rest == "chance to poison on hit with spell damage") {
            out.spellPoisonChancePct += val; return true;
        }

        return false;
    }

    namespace
    {
        // 충전 지속시간, 하나 더 얻을 확률, 최대까지 채울 확률.
        bool ParseChargeLine(std::string_view line, PassiveStatTotals& out)
        {
            double value;
            bool percent;
            std::string_view tail;
            if (!ParseLeadingNumber(line, value, percent, tail) || !percent) return false;
            if (tail == "increased endurance, frenzy and power charge duration") {
                for (auto& charge : out.charges) charge.durationIncPct += value;
                return true;
            }
            constexpr PerCharge<std::string_view> names{ "endurance", "frenzy", "power" };
            constexpr PerCharge<std::string_view> articles{ "an", "a", "a" };
            for (std::size_t i = 0; i < names.size(); ++i) {
                auto& charge = out.charges[i];
                const auto name = names[i];
                if (tail == std::format("increased {} charge duration", name)) charge.durationIncPct += value;
                else if (tail == std::format("chance when you gain {} {} charge to gain an additional {} charge", articles[i], name, name))
                    charge.additionalChancePct += value;
                else if (tail == std::format("chance that if you would gain {} charges, you instead gain up to maximum {} charges", name, name) ||
                    tail == std::format("chance that if you would gain {} charges, you instead gain up to your maximum number of {} charges", name, name))
                    charge.fillChancePct += value;
                else continue;
                return true;
            }
            return false;
        }
    }

    bool PassiveStatParser::ParsePoe2Effect(std::string_view statLine, PassiveStatTotals& out, bool keystone)
    {
        const auto normalized = ToLowerAscii(Trim(statLine));
        const std::string_view line = normalized;
        if (out.choiceRules && !keystone) {
            if (line == "enemies are intimidated for 4 seconds when you immobilise them") {
                out.intimidateOnImmobiliseSeconds = 4.0;
                return true;
            }
            if (line == "you have stolen sight while a blinded enemy is in your presence") {
                out.stolenSight = true;
                return true;
            }
            if (line == "cannot be blinded while on full life") {
                out.blindImmuneAtFullLife = true;
                return true;
            }
            if (line == "cannot be blinded") {
                out.blindImmune = true;
                return true;
            }
            if (line == "blind you inflict with hits against enemies is also applied to you") {
                out.shareBlindOnHit = true;
                return true;
            }
            if (line.contains("buried blade")) {
                double value;
                bool percent;
                std::string_view tail;
                const bool gain = line.starts_with("gain ");
                if (!ParseLeadingNumber(gain ? line.substr(5) : line, value, percent, tail) || value <= 0.0)
                    return false;
                if (gain && !percent && tail == "rage on melee hit while a buried blade is in your presence")
                    out.rageOnMeleeWithBlade += value;
                else if (gain) return false;
                else if (!percent && tail == "to buried blade limit" && value == std::floor(value))
                    out.buriedBladeLimitBonus += value;
                else if (!percent) return false;
                else if (tail == "increased damage while a buried blade is in your presence")
                    out.damageWithBladeIncPct += value;
                else if (tail == "increased damage while at least 5 buried blades are in your presence")
                    out.damageWithFiveBladesIncPct += value;
                else if (tail == "increased lightning damage while at least 5 buried blades are in your presence")
                    out.lightningWithFiveBladesIncPct += value;
                else if (tail == "increased rage effect per buried blade in your presence")
                    out.rageEffectPerBladeIncPct += value;
                else if (tail == "increased magnitude of shock you inflict per buried blade in your presence")
                    out.shockEffectPerBladeIncPct += value;
                else return false;
                return true;
            }
            constexpr std::string_view sandDisk = "sand disks have ";
            if (line.starts_with(sandDisk)) {
                double value;
                bool percent;
                std::string_view tail;
                if (!ParseLeadingNumber(line.substr(sandDisk.size()), value, percent, tail) ||
                    !percent || value <= 0.0) return false;
                if (tail == "increased area of effect") out.sandDiskAreaIncPct += value;
                else if (tail == "reduced area of effect") out.sandDiskAreaIncPct -= value;
                else return false;
                return true;
            }
            if (line.contains("infusion")) {
                if (line == "gain a power charge when you consume an elemental infusion") {
                    out.powerChargeOnInfusionConsumed = true;
                    return true;
                }
                if (line == "when collecting an elemental infusion, gain another different elemental infusion") {
                    out.differentInfusionOnCollect = true;
                    return true;
                }
                constexpr std::string_view skillsHave = "skills have ";
                const bool keep = line.starts_with(skillsHave);
                double value;
                bool percent;
                std::string_view tail;
                if (ParseLeadingNumber(keep ? line.substr(skillsHave.size()) : line, value, percent, tail) && value > 0.0) {
                    if (keep) {
                        if (!percent || tail != "chance to not remove elemental infusions but still count as consuming them") return false;
                        out.infusionKeepChancePct += value;
                        return true;
                    }
                    if (percent && tail == "increased elemental infusion duration") {
                        out.infusionDurationIncPct += value;
                        return true;
                    }
                    if (percent && tail == "chance when collecting an elemental infusion to gain an additional elemental infusion of the same type") {
                        out.infusionDuplicateChancePct += value;
                        return true;
                    }
                    if (!percent && value == std::floor(value)) {
                        const auto count = static_cast<std::int32_t>(value);
                        const bool all = tail == "to maximum number of elemental infusions";
                        const bool fire = tail == "to maximum fire infusions";
                        const bool cold = tail == "to maximum cold infusions";
                        const bool lightning = tail == "to maximum lightning infusions";
                        if (all || fire) out.maxFireInfusionBonus += count;
                        if (all || cold) out.maxColdInfusionBonus += count;
                        if (all || lightning) out.maxLightningInfusionBonus += count;
                        if (all || fire || cold || lightning) return true;
                    }
                }
            }
            if (line == "all flames of chayula that you manifest are purple") {
                out.purpleFlamesOnly = true;
                return true;
            }
            if (line == "all flames of chayula that you manifest are blue") {
                out.blueFlamesOnly = true;
                return true;
            }
            if (line == "all flames of chayula that you manifest are red") {
                out.redFlamesOnly = true;
                return true;
            }
            if (line == "5% increased maximum runic ward") {
                out.maxRunicWardIncPct += 5;
                return true;
            }
            if (line == "15% chance for remnants you create to grant their effects twice") {
                out.remnantDoubleChancePct += 15;
                return true;
            }
            if (line == "10% chance to create an additional remnant" || line == "5% chance to create an additional remnant") {
                out.remnantExtraChancePct += line.starts_with("10%") ? 10 : 5;
                return true;
            }
            constexpr std::string_view remnantRange = "remnants can be collected from ";
            constexpr std::string_view remnantEffect = "remnants you create have ";
            if (line.starts_with(remnantRange) || line.starts_with(remnantEffect)) {
                const bool range = line.starts_with(remnantRange);
                double value;
                bool percent;
                std::string_view tail;
                if (!ParseLeadingNumber(line.substr(range ? remnantRange.size() : remnantEffect.size()), value, percent, tail) ||
                    !percent || value <= 0 || tail != (range ? "further away" : "increased effect")) return false;
                (range ? out.remnantRangeIncPct : out.remnantEffectIncPct) += value;
                return true;
            }
            if (line == "projectiles deal 0% more hit damage to targets in the first 3.5 metres of their movement, scaling up with distance travelled to reach 20% after 7 metres") {
                out.farShot = true;
                return true;
            }
            if (line == "projectiles deal 20% more hit damage to targets in the first 3.5 metres of their movement, scaling down with distance travelled to reach 0% after 7 metres") {
                out.pointBlank = true;
                return true;
            }
            if (line == "chaos damage from hits also contributes to flammability and ignite magnitudes") {
                out.chaosCanIgnite = true;
                return true;
            }
            if (line == "chaos damage from hits also contributes to freeze buildup") {
                out.chaosCanFreeze = true;
                return true;
            }
            if (line == "chaos damage from hits also contributes to shock chance") {
                out.chaosCanShock = true;
                return true;
            }
            if (line == "skills which require glory generate 3 glory every 2 seconds" ||
                line == "skills which require glory generate 1 glory every 2 seconds") {
                out.periodicGlory += line.contains("3 glory") ? 3.0 : 1.0;
                return true;
            }
            if (line == "grants unravelling") {
                out.unravelling = true;
                return true;
            }
            if (line == "prevent 0.5% of life loss from hits per rage, up to a maximum of 50%, then lose that much life over 4 seconds") {
                out.delayHitLifeLoss = true;
                return true;
            }
            if (line == "30% less effects of rage") {
                out.lessRageEffect = true;
                return true;
            }
            if (line == "life leech can overflow maximum life") {
                out.overflowLifeLeech = true;
                return true;
            }
            if (line == "80% less amount of life leeched while on full life") {
                out.lessLeechAtFullLife = true;
                return true;
            }
            if (line == "deflect hits you take if you haven't deflected recently") {
                out.deflectAfterGap = true;
                return true;
            }
            if (line == "deflecting grants a frenzy charge if you haven't deflected recently") {
                out.frenzyAfterDeflectGap = true;
                return true;
            }
            constexpr std::string_view levels[]{
                "+2 to level of all skills with a strength requirement",
                "+2 to level of all skills with a dexterity requirement",
                "+2 to level of all skills with an intelligence requirement"
            };
            for (std::size_t i = 0; i < std::size(levels); ++i) {
                if (line != levels[i]) continue;
                out.requiredAttributeSkillLevels[i] += 2;
                return true;
            }
            double amount;
            bool isPercent;
            std::string_view suffix;
            if (ParseLeadingNumber(line, amount, isPercent, suffix) && isPercent && amount > 0.0) {
                if (suffix == "of maximum life converted to energy shield") {
                    out.convertLifeToEsPct += amount;
                    return true;
                }
                if (suffix == "to quality of all skills") {
                    out.allSkillQuality += amount;
                    return true;
                }
            }
            if (line.starts_with("add ") && ParseLeadingNumber(line.substr(4), amount, isPercent, suffix) && isPercent) {
                if (suffix == "of maximum energy shield to your stun threshold") out.esAsStunThresholdPct += amount;
                else if (suffix == "of maximum energy shield to your ailment threshold") out.esAsAilmentThresholdPct += amount;
                else if (suffix == "of maximum energy shield to your freeze threshold") out.esAsFreezeThresholdPct += amount;
                else return false;
                return true;
            }
        }
        if (!keystone) {
            if (line == "fully broken armour you inflict also increases fire damage taken from hits") {
                out.fullyBrokenFire = true;
                return true;
            }
            if (line == "fully broken armour you inflict also increases cold and lightning damage taken from hits") {
                out.fullyBrokenColdLightning = true;
                return true;
            }
            if (line == "fully broken armour you inflict increases all damage taken from hits instead") {
                out.fullyBrokenAllTypes = true;
                return true;
            }
            if (line == "enemies you fully armour break are maimed") {
                out.maimOnFullyBreakingArmour = true;
                return true;
            }
            if (line == "no inherent loss of rage") { out.noInherentRageLoss = true; return true; }
            if (line == "increases and reductions to mana regeneration rate also apply to rage regeneration rate") {
                out.manaRegenAppliesToRage = true;
                return true;
            }
            struct NumericLine {
                std::string_view prefix;
                std::string_view suffix;
                double PassiveStatTotals::*field;
                bool percent = true;
                double scale = 1.0;
            };
            static constexpr NumericLine effects[] = {
                {"break armour equal to ", "of hit damage dealt", &PassiveStatTotals::armourBreakHitPct},
                {"break ", "of armour on heavy stunning an enemy", &PassiveStatTotals::armourBreakOnStunPct},
                {"break ", "of armour on pinning an enemy", &PassiveStatTotals::armourBreakOnPinPct},
                {"break ", "increased armour", &PassiveStatTotals::armourBreakIncPct},
                {"hits break ", "increased armour on targets with ailments", &PassiveStatTotals::armourBreakAgainstAilmentsIncPct},
                {"", "increased armour break duration", &PassiveStatTotals::armourBreakDurationIncPct},
                {"", "increased effect of fully broken armour", &PassiveStatTotals::fullyBrokenEffectIncPct},
                {"gain ", "rage on melee hit", &PassiveStatTotals::ragePerMeleeHit, false},
                {"gain ", "rage on melee axe hit", &PassiveStatTotals::ragePerMeleeAxeHit, false},
                {"gain ", "rage when hit by an enemy", &PassiveStatTotals::rageWhenHit, false},
                {"gain ", "rage when your hit ignites a target", &PassiveStatTotals::rageOnIgnite, false},
                {"", "chance that if you would gain rage on hit, you instead gain up to your maximum rage", &PassiveStatTotals::rageFillChancePct},
                {"+", "to maximum rage", &PassiveStatTotals::maximumRageBonus, false},
                {"+", "to maximum rage while wielding an axe", &PassiveStatTotals::maximumRageWithAxe, false},
                {"inherent rage loss starts ", "second later", &PassiveStatTotals::rageLossDelayBonus, false},
                {"inherent rage loss starts ", "seconds later", &PassiveStatTotals::rageLossDelayBonus, false},
                {"", "faster start of inherent rage loss", &PassiveStatTotals::rageLossDelayFasterPct},
                {"inherent loss of rage is ", "slower", &PassiveStatTotals::rageLossSlowerPct},
                {"regenerate ", "of your maximum rage per second", &PassiveStatTotals::maximumRageRegenPerSecondPct},
                {"leech ", "of physical attack damage as life", &PassiveStatTotals::attackLifeLeechPct},
                {"leech ", "of physical attack damage as mana", &PassiveStatTotals::attackManaLeechPct},
                {"gain ", "life per enemy hit with attacks", &PassiveStatTotals::lifePerAttackHit, false},
                {"", "increased amount of mana leeched", &PassiveStatTotals::maxManaLeechRateIncPct},
                {"", "of spell damage leeched as life", &PassiveStatTotals::spellLifeLeechPct},
                {"", "of thorns damage leeched as life", &PassiveStatTotals::thornsLifeLeechPct},
                {"leech life ", "faster", &PassiveStatTotals::lifeLeechRateIncPct},
                {"leech life ", "slower", &PassiveStatTotals::lifeLeechRateIncPct, true, -1.0},
                {"", "increased amount of life leeched", &PassiveStatTotals::maxLifeLeechRateIncPct},
                {"", "of damage taken recouped as life", &PassiveStatTotals::lifeRecoupPct},
                {"", "of damage taken recouped as mana", &PassiveStatTotals::manaRecoupPct},
                {"", "of damage taken recouped as energy shield", &PassiveStatTotals::shieldRecoupPct},
                {"", "of elemental damage taken recouped as life", &PassiveStatTotals::elementalLifeRecoupPct},
                {"", "of elemental damage taken recouped as energy shield", &PassiveStatTotals::elementalShieldRecoupPct},
                {"", "of physical damage taken recouped as life", &PassiveStatTotals::physicalLifeRecoupPct},
                {"", "of damage taken from deflected hits recouped as life", &PassiveStatTotals::deflectedLifeRecoupPct},
                {"", "of physical damage prevented recouped as life", &PassiveStatTotals::preventedPhysicalLifeRecoupPct},
                {"", "increased speed of recoup effects", &PassiveStatTotals::recoupSpeedIncPct},
                {"", "chance to impale on spell hit", &PassiveStatTotals::spellImpaleChancePct},
                {"", "increased magnitude of impales inflicted with spells", &PassiveStatTotals::spellImpaleMagnitudeIncPct},
            };
            for (const auto& entry : effects) {
                if (!line.starts_with(entry.prefix) || !line.ends_with(entry.suffix)) continue;
                double value;
                bool percent;
                std::string_view tail;
                if (ParseLeadingNumber(line.substr(entry.prefix.size()), value, percent, tail) && percent == entry.percent && tail == entry.suffix) {
                    out.*entry.field += value * entry.scale;
                    return true;
                }
            }
            double recoup;
            bool percent;
            std::string_view tail;
            if (line.ends_with("recouped as life, mana and energy shield") && ParseLeadingNumber(line, recoup, percent, tail) &&
                percent && tail == "of damage taken recouped as life, mana and energy shield") {
                out.lifeRecoupPct += recoup;
                out.manaRecoupPct += recoup;
                out.shieldRecoupPct += recoup;
                return true;
            }
        }
        if (keystone) {
            // Check the whole keystone description before applying any of its effects.
            if (out.choiceRules && line == "modifiers which add a percentage of maximum energy shield to your stun or ailment threshold add a percentage of maximum mana to your stun or ailment threshold instead") {
                out.indomitableWill = true;
            }
            else if (out.choiceRules && line == "deal 20% more damage for 8 seconds when you are hit by an enemy when on low life") out.painAttunementOnHit = true;
            else if (out.choiceRules && line == "hits against you have 50% more critical damage bonus") out.painAttunementCritPenalty = true;
            else if (out.choiceRules && line == "withered you inflict also increases chaos hit damage taken") out.witheredAffectsChaosHits = true;
            else if (out.choiceRules && line == "you deal no damage over time") out.cannotDealDamageOverTime = true;
            else if (out.choiceRules && (line == "create lightning infusion remnants instead of fire" ||
                line == "create cold infusion remnants instead of lightning" ||
                line == "create fire infusion remnants instead of cold")) out.elementalEquilibrium = true;
            else if (line == "75% of damage converted to fire damage") out.convertToFirePct = 75.0;
            else if (line == "deal no non-fire damage") out.dealOnlyFire = true;
            else if (line == "fire spells convert 100% of fire damage to chaos damage") out.convertFireSpellToChaosPct = 100.0;
            else if (line == "chaos damage from fire spells contributes to flammability and ignite magnitudes") out.chaosFireSpellIgniteMagnitude = true;
            else if (line == "ignite inflicted with fire spells deals chaos damage instead of fire damage") out.fireSpellIgniteDealsChaos = true;
            else if (line == "you have no mana" || line == "skill mana costs converted to life costs") out.bloodMagic = true;
            else if (line == "maximum life is 1") out.chaosInoculation = true;
            else if (line == "immune to chaos damage and bleeding") out.chaosAndBleedImmune = true;
            else if (!out.choiceRules && line == "25% more skill speed while off hand is empty and you have a one-handed martial weapon equipped in your main hand") {
                out.moreOneHandEmptyOffHandSpeedPct = 25.0;
            }
            else if (line == "convert 100% of maximum energy shield to maximum mana") out.convertEsToManaPct = 100.0;
            else if (line == "mana costs are doubled") out.moreManaCostMult = 2.0;
            else if (line == "chance to evade is unlucky") out.unluckyEvade = true;
            else if (line == "chance to deflect is lucky") out.luckyDeflect = true;
            else if (line == "converts all evasion rating to armour") out.ironReflexes = true;
            else if (line == "all damage is taken from mana before life") out.mindOverMatterRatio = 1.0;
            else if (line == "50% less mana recovery rate") out.manaRecoveryMult = 0.5;
            else if (!out.choiceRules && line == "30% less critical damage bonus when on full life") out.fullLifeCritBonusMult = 0.7;
            else if (!out.choiceRules && line == "30% more critical damage bonus when on low life") out.lowLifeCritBonusMult = 1.3;
            else if (line == "gain power charges instead of frenzy charges") out.chargeGain[static_cast<std::size_t>(ChargeKind::Frenzy)] = ChargeKind::Power;
            else if (line == "gain frenzy charges instead of endurance charges") out.chargeGain[static_cast<std::size_t>(ChargeKind::Endurance)] = ChargeKind::Frenzy;
            else if (line == "gain endurance charges instead of power charges") out.chargeGain[static_cast<std::size_t>(ChargeKind::Power)] = ChargeKind::Endurance;
            else if (line == "excess life recovery from regeneration is applied to energy shield") out.excessLifeRegenToEs = true;
            else if (line == "energy shield does not recharge") out.esCannotRecharge = true;
            else if (line == "bleeding you inflict is aggravated") out.alwaysAggravateBleed = true;
            else if (line == "base bleeding duration is 1 second") out.bleedBaseDuration = 1.0;
            else if (line == "50% more magnitude of bleeding you inflict") out.bleedMagnitudeMult = 1.5;
            else return false;
            return true;
        }

        if (line == "energy shield does not recharge") { out.esCannotRecharge = true; return true; }
        if (line == "you are immune to bleeding") { out.bleedImmune = true; return true; }
        if (line == "deflected hits cannot inflict bleeding on you") { out.deflectPreventsBleed = true; return true; }
        if (line == "skills gain a base life cost equal to base mana cost") { out.matchingBaseLifeCost = true; return true; }
        if (line == "skills fire an additional projectile") { out.additionalProjectiles += 1.0; return true; }
        if (line == "no inherent mana regeneration") { out.noInherentManaRegen = true; return true; }
        if (line == "projectile damage builds pin") { out.projectilePin = true; return true; }
        if (line == "physical spell critical hits build pin") { out.pinPhysicalSpellCrit = true; return true; }
        if (line == "gain stun threshold equal to the lowest of evasion and armour on your helmet") {
            out.helmetStunThreshold = true;
            return true;
        }
        if (line == "you have no spirit") { out.noSpirit = true; return true; }

        using Member = double PassiveStatTotals::*;
        struct Stat
        {
            std::string_view words;
            Member field;
        };
        const auto apply = [&](const auto& stats, std::string_view words, double value) {
            for (const auto& stat : stats) {
                if (stat.words == words) {
                    out.*stat.field += value;
                    return true;
                }
            }
            return false;
        };
        double value = 0.0;
        bool percent = false;
        std::string_view tail;
        if (ParseLeadingNumber(line, value, percent, tail)) {
            if (percent && tail == "more stun buildup with critical hits") {
                out.critStunBuildupMore *= 1.0 + value / 100.0;
                return true;
            }
            if (!percent && tail == "to stun threshold") { out.flatStunThreshold += value; return true; }
            if (percent && tail == "more energy shield recharge rate") {
                out.moreEsRechargeRate *= 1.0 + value / 100.0;
                return true;
            }
            if (!percent && tail == "life") { out.flatLife += value; return true; }
            if (!percent && tail == "to maximum spirit") { out.flatSpirit += value; return true; }
            if (!percent && tail == "to spirit") { out.flatSpirit += value; return true; }
            if (!percent && tail == "to deflection rating") { out.flatDeflection += value; return true; }
            if (!percent && tail == "life regeneration per second") { out.flatLifeRegen += value; return true; }
            if (percent) {
                static constexpr Stat increased[]{
                    { "stun buildup", &PassiveStatTotals::stunBuildupIncPct },
                    { "stun buildup with melee damage", &PassiveStatTotals::meleeStunBuildupIncPct },
                    { "projectile stun buildup", &PassiveStatTotals::projectileStunBuildupIncPct },
                    { "stun buildup with maces", &PassiveStatTotals::maceStunBuildupIncPct },
                    { "withered magnitude", &PassiveStatTotals::witherMagnitudeIncPct },
                    { "thorns critical damage bonus", &PassiveStatTotals::thornsCritBonusIncPct },
                    { "thorns damage", &PassiveStatTotals::thornsDamageIncPct },
                    { "stun threshold", &PassiveStatTotals::stunThresholdIncPct },
                    { "pin buildup", &PassiveStatTotals::pinBuildupIncPct },
                    { "pin duration", &PassiveStatTotals::pinDurationIncPct },
                    { "magnitude of daze", &PassiveStatTotals::dazeMagnitudeIncPct },
                    { "daze duration", &PassiveStatTotals::dazeDurationIncPct },
                    { "blind effect", &PassiveStatTotals::blindEffectIncPct },
                    { "blind duration", &PassiveStatTotals::blindDurationIncPct },
                    { "hinder duration", &PassiveStatTotals::hinderDurationIncPct },
                    { "effect of incision", &PassiveStatTotals::incisionEffectIncPct },
                    { "presence area of effect", &PassiveStatTotals::presenceAreaIncPct },
                    { "surrounded area of effect", &PassiveStatTotals::surroundedAreaIncPct },
                    { "damage taken", &PassiveStatTotals::incDamageTakenPct },
                    { "evasion rating", &PassiveStatTotals::incEvasionPct },
                    { "attack critical hit chance", &PassiveStatTotals::incAttackCritChancePct },
                    { "chance to block", &PassiveStatTotals::incBlockChancePct },
                    { "global physical damage", &PassiveStatTotals::incPhysicalDamagePct },
                    { "spell physical damage", &PassiveStatTotals::incPhysicalSpellDamagePct },
                    { "mana regeneration rate", &PassiveStatTotals::incManaRegenPct },
                    { "mana regeneration rate while on full life", &PassiveStatTotals::fullLifeManaRegenIncPct },
                    { "mana regeneration rate while moving", &PassiveStatTotals::movingManaRegenIncPct },
                    { "mana regeneration rate while stationary", &PassiveStatTotals::stationaryManaRegenIncPct },
                    { "block chance", &PassiveStatTotals::incBlockChancePct },
                    { "critical hit chance", &PassiveStatTotals::incGlobalCritChancePct },
                    { "critical hit chance for spells", &PassiveStatTotals::incSpellCritChancePct },
                    { "critical hit chance for attacks", &PassiveStatTotals::incAttackCritChancePct },
                    { "melee critical hit chance", &PassiveStatTotals::incMeleeCritChancePct },
                    { "critical damage bonus", &PassiveStatTotals::globalCritBonusIncPct },
                    { "critical damage bonus for attack damage", &PassiveStatTotals::attackCritBonusIncPct },
                    { "critical spell damage bonus", &PassiveStatTotals::spellCritBonusIncPct },
                    { "area of effect for attacks", &PassiveStatTotals::attackAreaIncPct },
                    { "projectile damage", &PassiveStatTotals::projectileDamageIncPct },
                    { "bolt speed", &PassiveStatTotals::boltSpeedIncPct },
                    { "immobilisation buildup", &PassiveStatTotals::immobilisationBuildupIncPct },
                    { "effect of arcane surge on you", &PassiveStatTotals::arcaneSurgeEffectIncPct },
                    { "damage while you have an active charm", &PassiveStatTotals::activeCharmDamageIncPct },
                    { "cold damage while affected by herald of ice", &PassiveStatTotals::heraldIceColdDamageIncPct },
                    { "fire damage while affected by herald of ash", &PassiveStatTotals::heraldAshFireDamageIncPct },
                    { "lightning damage while affected by herald of thunder", &PassiveStatTotals::heraldThunderLightningDamageIncPct },
                    { "flammability magnitude", &PassiveStatTotals::flammabilityIncPct },
                    { "life regeneration rate", &PassiveStatTotals::incLifeRegenPct },
                    { "life regeneration rate while moving", &PassiveStatTotals::movingLifeRegenIncPct },
                    { "life regeneration rate while stationary", &PassiveStatTotals::stationaryLifeRegenIncPct },
                    { "life recovery rate", &PassiveStatTotals::incLifeRecoveryPct },
                    { "mana recovery rate", &PassiveStatTotals::incManaRecoveryPct },
                    { "freeze buildup", &PassiveStatTotals::incFreezeBuildupPct },
                    { "elemental ailment threshold", &PassiveStatTotals::elementalAilmentThresholdIncPct },
                    { "freeze threshold", &PassiveStatTotals::freezeThresholdIncPct },
                    { "attack area damage", &PassiveStatTotals::attackAreaDamageIncPct },
                    { "spell area damage", &PassiveStatTotals::spellAreaDamageIncPct },
                    { "cooldown recovery rate", &PassiveStatTotals::cooldownRecoveryIncPct },
                    { "skill effect duration", &PassiveStatTotals::skillDurationIncPct },
                    { "skill speed with channelling skills", &PassiveStatTotals::channellingSpeedIncPct },
                    { "chance to inflict ailments", &PassiveStatTotals::incAilmentChancePct },
                    { "magnitude of ailments you inflict", &PassiveStatTotals::incAilmentMagnitudePct },
                    { "deflection rating", &PassiveStatTotals::incDeflectionPct },
                    { "deflection rating while moving", &PassiveStatTotals::movingDeflectionIncPct },
                    { "spirit", &PassiveStatTotals::incSpiritPct },
                    { "elemental damage with attacks", &PassiveStatTotals::incElementalAttackDamagePct },
                    { "movement speed", &PassiveStatTotals::incMovementSpeedPct },
                    { "movement speed while sprinting", &PassiveStatTotals::incSprintingMovementSpeedPct },
                    { "movement speed while dual wielding", &PassiveStatTotals::incDualWieldMovementSpeedPct },
                    { "movement speed while you have energy shield", &PassiveStatTotals::incEsMovementSpeedPct },
                    { "movement speed while you have an active charm", &PassiveStatTotals::incCharmMovementSpeedPct },
                    { "life cost of skills", &PassiveStatTotals::incLifeCostPct },
                    { "cost efficiency", &PassiveStatTotals::costEfficiencyPct },
                    { "cost efficiency of skills", &PassiveStatTotals::costEfficiencyPct },
                    { "cost efficiency of attacks", &PassiveStatTotals::attackCostEfficiencyPct },
                    { "cost efficiency of spells", &PassiveStatTotals::spellCostEfficiencyPct },
                    { "mana cost efficiency", &PassiveStatTotals::manaCostEfficiencyPct },
                    { "mana cost efficiency of skills", &PassiveStatTotals::manaCostEfficiencyPct },
                    { "mana cost efficiency of attacks", &PassiveStatTotals::manaAttackCostEfficiencyPct },
                    { "mana cost efficiency of spells", &PassiveStatTotals::manaSpellCostEfficiencyPct },
                    { "life cost efficiency", &PassiveStatTotals::lifeCostEfficiencyPct },
                    { "life cost efficiency of skills", &PassiveStatTotals::lifeCostEfficiencyPct },
                    { "spell damage with spells that cost life", &PassiveStatTotals::lifeCostSpellDamageIncPct },
                    { "projectile speed", &PassiveStatTotals::projectileSpeedIncPct },
                    { "projectile speed for spell skills", &PassiveStatTotals::spellProjectileSpeedIncPct },
                    { "chance to inflict ailments with projectiles", &PassiveStatTotals::projectileAilmentChanceIncPct },
                    { "reservation efficiency of herald skills", &PassiveStatTotals::heraldReservationEfficiencyPct },
                    { "attack and cast speed with elemental skills", &PassiveStatTotals::elementalSkillSpeedIncPct },
                    { "attack and cast speed with lightning skills", &PassiveStatTotals::lightningSkillSpeedIncPct },
                    { "cast speed with cold skills", &PassiveStatTotals::coldCastSpeedIncPct },
                    { "cast speed when on low life", &PassiveStatTotals::lowLifeCastSpeedIncPct },
                    { "cast speed when on full life", &PassiveStatTotals::fullLifeCastSpeedIncPct },
                    { "cast speed while on low life", &PassiveStatTotals::lowLifeCastSpeedIncPct },
                    { "cast speed while on full life", &PassiveStatTotals::fullLifeCastSpeedIncPct },
                    { "armour and evasion rating when on low life", &PassiveStatTotals::lowLifeArmourAndEvasionIncPct },
                    { "evasion rating when on full life", &PassiveStatTotals::fullLifeEvasionIncPct },
                    { "evasion rating while moving", &PassiveStatTotals::movingEvasionIncPct },
                    { "armour while stationary", &PassiveStatTotals::stationaryArmourIncPct },
                    { "armour from equipped body armour", &PassiveStatTotals::bodyArmourIncPct },
                    { "evasion rating from equipped body armour", &PassiveStatTotals::bodyEvasionIncPct },
                    { "energy shield from equipped body armour", &PassiveStatTotals::bodyEsIncPct },
                    { "energy shield from equipped helmet", &PassiveStatTotals::helmetEsIncPct },
                    { "attack cold damage", &PassiveStatTotals::attackColdDamageIncPct },
                    { "armour, evasion and energy shield from equipped shield", &PassiveStatTotals::shieldDefencesIncPct },
                    { "attack damage while dual wielding", &PassiveStatTotals::dualWieldAttackDamageIncPct },
                    { "attack speed while dual wielding", &PassiveStatTotals::dualWieldAttackSpeedIncPct },
                    { "attack damage while on low life", &PassiveStatTotals::lowLifeAttackDamageIncPct },
                    { "attack damage while on full life", &PassiveStatTotals::fullLifeAttackDamageIncPct },
                    { "attack damage while moving", &PassiveStatTotals::movingAttackDamageIncPct },
                    { "life regeneration rate while on low life", &PassiveStatTotals::lowLifeLifeRegenIncPct },
                    { "spell damage while wielding a melee weapon", &PassiveStatTotals::meleeWeaponSpellDamageIncPct },
                    { "damage with hits against enemies affected by elemental ailments", &PassiveStatTotals::hitDamageIncAgainstElementalAilmentsPct },
                    { "damage with hits against enemies that are affected by elemental ailments", &PassiveStatTotals::hitDamageIncAgainstElementalAilmentsPct },
                    { "damage with hits against enemies affected by ailments", &PassiveStatTotals::hitDamageIncAgainstAnyAilmentsPct },
                    { "damage with hits against ignited enemies", &PassiveStatTotals::hitDamageIncAgainstIgnitedPct },
                    { "damage with hits against burning enemies", &PassiveStatTotals::hitDamageIncAgainstBurningPct },
                    { "damage with hits against frozen enemies", &PassiveStatTotals::hitDamageIncAgainstFrozenPct },
                };
                bool reduced = tail.starts_with("reduced ");
                if (reduced || tail.starts_with("increased ")) {
                    const auto words = tail.substr(reduced ? 8 : 10);
                    const double change = reduced ? -value : value;
                    if (apply(increased, words, change)) return true;
                    static constexpr Stat bundleIncreased[]{
                        { "charm charges gained", &PassiveStatTotals::charmChargesGainIncPct },
                        { "charm effect duration", &PassiveStatTotals::charmDurationIncPct },
                        { "magnitude of bleeding you inflict with critical hits", &PassiveStatTotals::critBleedMagnitudeIncPct },
                        { "magnitude of shock you inflict with critical hits", &PassiveStatTotals::critShockMagnitudeIncPct },
                        { "magnitude of damaging ailments you inflict with critical hits", &PassiveStatTotals::critDamagingAilmentMagnitudeIncPct },
                        { "magnitude of non-damaging ailments you inflict with critical hits", &PassiveStatTotals::critNonDamagingAilmentMagnitudeIncPct },
                    };
                    static constexpr Stat bundleReduced[]{
                        { "charm charges used", &PassiveStatTotals::charmChargesUsedRedPct },
                        { "freeze duration on you", &PassiveStatTotals::incomingFreezeDurationRedPct },
                        { "shock duration on you", &PassiveStatTotals::incomingShockDurationRedPct },
                        { "ignite duration on you", &PassiveStatTotals::incomingIgniteDurationRedPct },
                        { "duration of bleeding on you", &PassiveStatTotals::incomingBleedDurationRedPct },
                        { "magnitude of bleeding on you", &PassiveStatTotals::incomingBleedMagnitudeRedPct },
                        { "effect of chill on you", &PassiveStatTotals::incomingChillEffectRedPct },
                        { "effect of non-damaging ailments on you", &PassiveStatTotals::incomingNonDamagingAilmentEffectRedPct },
                        { "slowing potency of debuffs on you", &PassiveStatTotals::incomingSlowPotencyRedPct },
                    };
                    if (reduced ? apply(bundleReduced, words, value) : apply(bundleIncreased, words, value)) return true;
                    const auto with = words.find(" with ");
                    if (with != std::string_view::npos) {
                        static constexpr std::pair<std::string_view, PassiveWeapon> weapons[]{
                            { "one handed weapons", PassiveWeapon::OneHand },
                            { "one handed melee weapons", PassiveWeapon::OneHand },
                            { "two handed weapons", PassiveWeapon::TwoHand },
                            { "two handed melee weapons", PassiveWeapon::TwoHand },
                            { "swords", PassiveWeapon::Sword },
                            { "axes", PassiveWeapon::Axe },
                            { "maces", PassiveWeapon::Mace },
                            { "daggers", PassiveWeapon::Dagger },
                            { "bows", PassiveWeapon::Bow },
                            { "crossbows", PassiveWeapon::Crossbow },
                        };
                        for (const auto& [weapon, kind] : weapons) {
                            if (weapon != words.substr(with + 6)) continue;
                            auto& stats = out.weapons[static_cast<std::size_t>(kind)];
                            const auto stat = words.substr(0, with);
                            if (stat == "damage") stats.damageIncPct += change;
                            else if (stat == "physical damage" && (kind == PassiveWeapon::Bow || kind == PassiveWeapon::Crossbow))
                                stats.physicalDamageIncPct += change;
                            else if (stat == "attack speed") stats.speedIncPct += change;
                            else if (stat == "critical hit chance") stats.critChanceIncPct += change;
                            else if (stat == "critical damage bonus") stats.critBonusIncPct += change;
                            else break;
                            return true;
                        }
                    }
                    if (words == "ailment and stun threshold") {
                        out.ailmentThresholdIncPct += change;
                        out.stunThresholdIncPct += change;
                        return true;
                    }
                    if (words == "skill speed") {
                        out.incAttackSpeedPct += change;
                        out.incCastSpeedPct += change;
                        return true;
                    }
                    if (words == "armour, evasion and energy shield") {
                        out.incArmourAndEvasionPct += change;
                        out.incEnergyShieldPct += change;
                        return true;
                    }
                    if (words == "maximum life, mana and energy shield") {
                        out.incLifePct += change;
                        out.incManaPct += change;
                        out.incEnergyShieldPct += change;
                        return true;
                    }
                    struct AilmentStat
                    {
                        std::string_view words;
                        AilmentKind kind;
                        double PassiveAilmentStats::*field;
                    };
                    static constexpr AilmentStat ailments[]{
                        { "chance to shock", AilmentKind::Shock, &PassiveAilmentStats::chanceIncPct },
                        { "chance to poison", AilmentKind::Poison, &PassiveAilmentStats::chanceIncPct },
                        { "chance to ignite", AilmentKind::Ignite, &PassiveAilmentStats::chanceIncPct },
                        { "ignite magnitude", AilmentKind::Ignite, &PassiveAilmentStats::magnitudeIncPct },
                        { "magnitude of poison you inflict", AilmentKind::Poison, &PassiveAilmentStats::magnitudeIncPct },
                        { "magnitude of bleeding you inflict", AilmentKind::Bleed, &PassiveAilmentStats::magnitudeIncPct },
                        { "magnitude of shock you inflict", AilmentKind::Shock, &PassiveAilmentStats::magnitudeIncPct },
                        { "magnitude of chill you inflict", AilmentKind::Chill, &PassiveAilmentStats::magnitudeIncPct },
                        { "ignite duration on enemies", AilmentKind::Ignite, &PassiveAilmentStats::durationIncPct },
                        { "shock duration", AilmentKind::Shock, &PassiveAilmentStats::durationIncPct },
                        { "chill duration on enemies", AilmentKind::Chill, &PassiveAilmentStats::durationIncPct },
                        { "poison duration", AilmentKind::Poison, &PassiveAilmentStats::durationIncPct },
                        { "bleeding duration", AilmentKind::Bleed, &PassiveAilmentStats::durationIncPct },
                        { "freeze duration on enemies", AilmentKind::Freeze, &PassiveAilmentStats::durationIncPct },
                    };
                    for (const auto& stat : ailments) {
                        if (words == stat.words) {
                            out.ailments[static_cast<std::size_t>(stat.kind)].*stat.field += change;
                            return true;
                        }
                    }
                    if (words == "duration of damaging ailments on enemies") {
                        for (auto kind : { AilmentKind::Bleed, AilmentKind::Ignite, AilmentKind::Poison }) {
                            out.ailments[static_cast<std::size_t>(kind)].durationIncPct += change;
                        }
                        return true;
                    }
                    if (words == "duration of ignite, shock and chill on enemies" ||
                        words == "duration of elemental ailments on enemies") {
                        for (auto kind : { AilmentKind::Ignite, AilmentKind::Shock, AilmentKind::Chill }) {
                            out.ailments[static_cast<std::size_t>(kind)].durationIncPct += change;
                        }
                        if (words == "duration of elemental ailments on enemies") {
                            out.ailments[static_cast<std::size_t>(AilmentKind::Freeze)].durationIncPct += change;
                        }
                        return true;
                    }
                    if (words == "chill and freeze duration on enemies") {
                        out.ailments[static_cast<std::size_t>(AilmentKind::Chill)].durationIncPct += change;
                        out.ailments[static_cast<std::size_t>(AilmentKind::Freeze)].durationIncPct += change;
                        return true;
                    }
                    if (words == "magnitude of damaging ailments you inflict" ||
                        words == "magnitude of non-damaging ailments you inflict") {
                        const bool damaging = words.starts_with("magnitude of damaging");
                        for (const auto kind : damaging
                            ? std::array{ AilmentKind::Ignite, AilmentKind::Bleed, AilmentKind::Poison }
                            : std::array{ AilmentKind::Chill, AilmentKind::Shock, AilmentKind::Freeze }) {
                            if (kind != AilmentKind::Freeze) {
                                out.ailments[static_cast<std::size_t>(kind)].magnitudeIncPct += change;
                            }
                        }
                        return true;
                    }
                    if (reduced && (words == "area of effect" || words == "cast speed" || words == "damage" ||
                        words == "spell damage" || words == "armour" || words == "maximum energy shield" ||
                        words == "energy shield recharge rate")) {
                        return PassiveStatParser::ParseLine(std::to_string(-value) + "% increased " + std::string(words), out);
                    }
                }
                if (tail == "chance to inflict bleeding on hit") { out.bleedChancePct += value; return true; }
                if (tail == "chance to inflict poison on hit") { out.poisonChancePct += value; return true; }
                if (tail == "of skill mana costs converted to life costs") { out.manaAsLifeCostPct += value; return true; }
                if (tail == "of damage taken bypasses energy shield") { out.energyShieldBypassPct += value; return true; }
                if (tail == "of spell mana cost converted to life cost") { out.spellManaAsLifeCostPct += value; return true; }
                if (tail == "chance to pierce an enemy") { out.projectilePierceChancePct += value; return true; }
                if (tail == "surpassing chance to fire an additional projectile") { out.additionalProjectileChancePct += value; return true; }
                if (tail == "chance for lightning skills to chain an additional time") { out.additionalChainChancePct += value; return true; }
                constexpr std::string_view spellProj = "chance for spell skills to fire ";
                if (tail.starts_with(spellProj)) {
                    double count = 0.0;
                    bool countPct = false;
                    std::string_view suffix;
                    if (ParseLeadingNumber(tail.substr(spellProj.size()), count, countPct, suffix) && !countPct &&
                        count >= 1 && count < out.additionalSpellProjectilesChancePct.size() && std::floor(count) == count &&
                        suffix == "additional projectiles") {
                        out.additionalSpellProjectilesChancePct[static_cast<std::size_t>(count)] += value;
                        return true;
                    }
                }
                if (tail == "of damage is taken from mana before life" || tail == "of damage taken from mana before life") {
                    out.mindOverMatterRatio = std::clamp(out.mindOverMatterRatio + value / 100.0, 0.0, 1.0);
                    return true;
                }
                if (tail == "reduced duration of ailments on you") { out.reducedIncomingAilmentDurationPct += value; return true; }
                if (tail == "reduced magnitude of ignite on you") { out.reducedIncomingIgniteMagnitudePct += value; return true; }
                if (tail == "reduced effect of shock on you") { out.reducedIncomingShockMagnitudePct += value; return true; }
                if (tail == "to maximum block chance") {
                    out.attackBlockMaxBonusPct += value;
                    out.spellBlockMaxBonusPct += value;
                    return true;
                }
                if (tail == "to all maximum resistances") {
                    out.equipment.sharedMaxFireResist += value;
                    out.maxFireResistBonus += value;
                    out.maxColdResistBonus += value;
                    out.maxLightningResistBonus += value;
                    out.maxChaosResistBonus += value;
                    return true;
                }
                if ((tail == "chance to daze on hit" || tail == "chance to inflict daze with hits")) { out.dazeChancePct += value; return true; }
                if (tail == "chance to blind enemies on hit") { out.blindChancePct += value; return true; }
                if (tail == "chance to blind enemies on hit with attacks") { out.attackBlindChancePct += value; return true; }
                if (tail == "chance to hinder enemies on hit with spells") { out.spellHinderChancePct += value; return true; }
                if (tail == "chance for attack hits to apply incision") { out.incisionChancePct += value; return true; }
                if (tail == "chance for attack hits to apply ten incision") { out.tenIncisionChancePct += value; return true; }
                if (tail == "chance for attacks to maim on hit") { out.attackMaimChancePct += value; return true; }
                if (tail == "chance to daze enemies whose hits you block with a raised shield") { out.shieldBlockDazeChancePct += value; return true; }
                if (tail == "to thorns critical hit chance") { out.thornsBaseCritPct += value; return true; }
                if (tail == "to critical hit chance") { out.baseGlobalCritPct += value; return true; }
                if (tail == "slower start of energy shield recharge") { out.fasterEsRechargeStartPct -= value; return true; }
                if (tail == "to amount of damage prevented by deflection") { out.deflectReductionBonusPct += value; return true; }
                if (tail == "of armour also applies to elemental damage") {
                    for (auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) {
                        out.armourAppliesPct[static_cast<std::size_t>(type)] += value;
                    }
                    return true;
                }
                static constexpr std::string_view armourTails[]{
                    "of armour also applies to fire damage", "of armour also applies to cold damage",
                    "of armour also applies to lightning damage"
                };
                for (std::size_t i = 0; i < std::size(armourTails); ++i) {
                    if (tail == armourTails[i]) {
                        out.armourAppliesPct[static_cast<std::size_t>(DamageType::Fire) + i] += value;
                        return true;
                    }
                }
            }
        }

        struct PrefixStat
        {
            std::string_view prefix;
            std::string_view suffix;
            Member field;
            bool percent = true;
            double sign = 1.0;
        };
        if (line == "arcane surge grants more life regeneration rate instead of mana regeneration rate") {
            out.arcaneSurgeRegeneratesLife = true;
            return true;
        }
        if (line == "increases and reductions to projectile speed also apply to damage with bows") {
            out.projectileSpeedIncreasesBowDamage = true;
            return true;
        }
        if (line == "gain an endurance charge when you heavy stun a rare or unique enemy") {
            ++out.enduranceOnRareHeavyStun;
            return true;
        }
        if (ParseChargeLine(line, out)) return true;
        if (line == "arrows pierce an additional target") {
            ++out.bowExtraPierce;
            return true;
        }
        const auto applyPrefixed = [&](const PrefixStat& stat) {
            if (!line.starts_with(stat.prefix) || !line.ends_with(stat.suffix) ||
                !ParseLeadingNumber(line.substr(stat.prefix.size()), value, percent, tail) ||
                percent != stat.percent || tail != stat.suffix) return false;
            out.*stat.field += value * stat.sign;
            return true;
        };
        if (out.choiceRules) {
            static constexpr PrefixStat previewStats[]{
                { "opening blows deal ", "increased damage", &PassiveStatTotals::openingBlowDamageIncPct },
                { "opening blows have ", "increased critical damage bonus", &PassiveStatTotals::critBonusOpeningPct },
                { "gain ", "life on dealing an opening blow", &PassiveStatTotals::lifePerOpeningBlow, false },
                { "enemies blinded by you have ", "reduced critical hit chance", &PassiveStatTotals::blindEnemyCritReductionPct },
                { "leech mana ", "faster", &PassiveStatTotals::manaLeechFasterPct },
                { "gain ", "of damage as extra physical damage against pinned enemies", &PassiveStatTotals::physicalAsExtraVsPinnedPct },
                { "projectiles deal ", "increased damage with hits for each time they have pierced", &PassiveStatTotals::projectileHitDamagePerPiercePct },
                { "", "increased critical damage bonus against stunned enemies", &PassiveStatTotals::critBonusVsStunnedPct },
                { "", "increased critical damage bonus against bleeding enemies", &PassiveStatTotals::critBonusVsBleedingPct },
                { "", "increased critical damage bonus against enemies that are on low life", &PassiveStatTotals::critBonusVsLowLifePct },
                { "", "increased critical damage bonus against enemies with fully broken armour", &PassiveStatTotals::critBonusVsFullyBrokenPct },
                { "bow attacks have ", "surpassing chance to fire an additional projectile", &PassiveStatTotals::bowExtraArrowChancePct },
                { "", "surpassing chance for slam skills you use yourself to cause an aftershock", &PassiveStatTotals::aftershockChancePct },
                { "", "surpassing chance for slam skills to cause an aftershock", &PassiveStatTotals::aftershockChancePct },
                { "", "surpassing chance for mace slam skills you use yourself to cause an aftershock", &PassiveStatTotals::maceAftershockChancePct },
                { "", "increased spell damage while wielding a martial weapon", &PassiveStatTotals::martialWeaponSpellDamageIncPct },
                { "", "increased area of effect while wielding a two handed melee weapon", &PassiveStatTotals::twoHandMeleeAreaIncPct },
                { "", "increased spirit reservation efficiency of skills", &PassiveStatTotals::spiritReservationEfficiencyPct },
                { "", "increased attack speed per 20 dexterity, up to a maximum of 12%", &PassiveStatTotals::attackSpeedPer20DexUpTo12Pct },
                { "critical hits break ", "increased armour", &PassiveStatTotals::armourBreakOnCritIncPct },
            };
            if (std::ranges::any_of(previewStats, applyPrefixed)) return true;
        }
        static constexpr PrefixStat prefixed[]{
            { "skills have ", "chance to not remove charges but still count as consuming them", &PassiveStatTotals::chargeKeepChancePct },
            { "recover ", "of maximum life for each endurance charge consumed", &PassiveStatTotals::lifePerEnduranceConsumedPct },
            { "recover ", "of maximum mana when you consume a power charge", &PassiveStatTotals::manaOnPowerConsumedPct },
            { "spells consume a power charge if able to deal ", "more damage", &PassiveStatTotals::powerChargeSpellMorePct },
            { "meta skills have ", "increased reservation efficiency", &PassiveStatTotals::metaReservationEfficiencyPct },
            { "enemies frozen by you have ", "to cold resistance", &PassiveStatTotals::coldResistReductionWhileFrozenPct, true, -1.0 },
            { "enemies ignited by you have ", "to fire resistance", &PassiveStatTotals::fireResistReductionWhileIgnitedPct, true, -1.0 },
            { "", "chance to gain arcane surge when you deal a critical hit", &PassiveStatTotals::arcaneSurgeOnCritChancePct },
            { "", "chance to gain onslaught on killing blow with axes", &PassiveStatTotals::onslaughtOnAxeKillChancePct },
            { "buffs on you expire ", "slower", &PassiveStatTotals::buffExpirySlowerPct },
            { "", "surpassing chance to fire an additional arrow", &PassiveStatTotals::bowExtraArrowChancePct },
            { "meta skills gain ", "increased energy", &PassiveStatTotals::metaEnergyGainIncPct },
            { "", "chance for trigger skills to refund half of energy spent", &PassiveStatTotals::metaHalfEnergyRefundChancePct },
            { "charms applied to you have ", "increased effect", &PassiveStatTotals::charmEffectIncPct },
            { "charms applied to you have ", "increased effect per empty charm slot", &PassiveStatTotals::charmEffectPerEmptySlotIncPct },
            { "", "chance for charms you use to not consume charges", &PassiveStatTotals::charmFreeUseChancePct },
            { "charms gain ", "charges per second", &PassiveStatTotals::charmChargeRegenPerSec, false },
            { "recover ", "of maximum mana when a charm is used", &PassiveStatTotals::charmManaRecoveryPct },
            { "debuffs on you expire ", "faster", &PassiveStatTotals::debuffExpiryFasterPct },
            { "", "chance to inflict bleeding on critical hit with attacks", &PassiveStatTotals::critAttackBleedChancePct },
            { "recover ", "life when you block", &PassiveStatTotals::lifeOnBlock, false },
            { "", "life gained when you block", &PassiveStatTotals::lifeOnBlock, false },
            { "", "mana gained when you block", &PassiveStatTotals::manaOnBlock, false },
            { "", "chance for slam skills you use yourself to cause an additional aftershock", &PassiveStatTotals::aftershockChancePct },
            { "", "chance for slam skills to cause an additional aftershock", &PassiveStatTotals::aftershockChancePct },
            { "", "chance for mace slam skills you use yourself to cause an additional aftershock", &PassiveStatTotals::maceAftershockChancePct },
            { "slam skills you use yourself have ", "increased aftershock area of effect", &PassiveStatTotals::aftershockAreaIncPct },
            { "herald skills deal ", "increased damage", &PassiveStatTotals::heraldDamageIncPct },
            { "herald skills have ", "increased area of effect", &PassiveStatTotals::heraldAreaIncPct },
            { "", "to critical hit chance of herald skills", &PassiveStatTotals::heraldBaseCritPct },
            { "gain deflection rating equal to ", "of evasion rating", &PassiveStatTotals::evasionAsDeflectionPct },
            { "gain deflection rating equal to ", "of armour", &PassiveStatTotals::armourAsDeflectionPct },
            { "gain ", "of evasion rating as extra armour", &PassiveStatTotals::evasionAsExtraArmourPct },
            { "unwithered enemies are withered for ", "seconds when they enter your presence", &PassiveStatTotals::witherPresenceSeconds, false },
            { "enemies you apply incision to take ", "increased physical damage per incision", &PassiveStatTotals::incisionPhysicalTakenPct },
            { "enemies are maimed for ", "seconds after becoming unpinned", &PassiveStatTotals::maimAfterUnpinSeconds, false },
            { "withered also causes enemies to deal ", "reduced damage", &PassiveStatTotals::witherEnemyDamageReductionPct },
            { "body armour grants ", "increased thorns damage", &PassiveStatTotals::bodyGrantsThornsIncPct },
            { "gain physical thorns damage equal to ", "of item armour on equipped body armour", &PassiveStatTotals::bodyArmourAsThornsPct },
            { "stun threshold is based on ", "of your energy shield instead of life", &PassiveStatTotals::esInsteadOfLifeStunThresholdPct },
            { "gain additional stun threshold equal to ", "of maximum energy shield", &PassiveStatTotals::esAsStunThresholdPct },
            { "gain additional stun threshold equal to ", "of item armour on equipped armour items", &PassiveStatTotals::itemArmourAsStunThresholdPct },
            { "recover ", "of maximum life when you heavy stun a rare or unique enemy", &PassiveStatTotals::heavyStunRareRecoveryPct },
            { "attacks have ", "chance to maim on hit", &PassiveStatTotals::attackMaimChancePct },
            { "projectiles deal ", "increased damage", &PassiveStatTotals::projectileDamageIncPct },
            { "gain additional ailment threshold equal to ", "of maximum energy shield", &PassiveStatTotals::esAsAilmentThresholdPct },
            { "gain ", "of maximum energy shield as additional freeze threshold", &PassiveStatTotals::esAsFreezeThresholdPct },
            { "regenerate ", "of maximum life per second", &PassiveStatTotals::percentLifeRegen },
            { "regenerate ", "of maximum life per second while on low life", &PassiveStatTotals::lowLifePercentLifeRegen },
            { "regenerate ", "of maximum life per second while stationary", &PassiveStatTotals::stationaryPercentLifeRegen },
            { "regenerate ", "life per second", &PassiveStatTotals::flatLifeRegen, false },
            { "spell skills have ", "increased area of effect", &PassiveStatTotals::spellAreaIncPct },
            { "spell skills have ", "reduced area of effect", &PassiveStatTotals::spellAreaIncPct, true, -1.0 },
            { "triggered spells deal ", "increased spell damage", &PassiveStatTotals::triggeredSpellDamageIncPct },
            { "channelling skills deal ", "increased damage", &PassiveStatTotals::channellingDamageIncPct },
            { "attacks have ", "to critical hit chance", &PassiveStatTotals::baseAttackCritPct },
            { "prevent ", "of damage from deflected hits", &PassiveStatTotals::deflectReductionBonusPct },
            { "prevent ", "of damage from deflected critical hits", &PassiveStatTotals::deflectReductionCritBonusPct },
            { "hits against you have ", "reduced critical damage bonus", &PassiveStatTotals::reducedIncomingCritBonusPct },
            { "you take ", "of damage from blocked hits", &PassiveStatTotals::blockedHitDamageTakenPct },
            { "attack skills deal ", "increased damage while holding a shield", &PassiveStatTotals::shieldAttackDamageIncPct },
            { "projectiles have ", "chance for an additional projectile when forking", &PassiveStatTotals::additionalForkProjectileChancePct },
            { "aura skills have ", "increased magnitudes", &PassiveStatTotals::auraMagnitudeIncPct },
            { "recover ", "of maximum life on kill", &PassiveStatTotals::lifeRecoveryOnKillPct },
            { "recover ", "of maximum mana on kill", &PassiveStatTotals::manaRecoveryOnKillPct },
            { "gain ", "energy shield when you block", &PassiveStatTotals::esOnBlock, false },
            { "gain ", "life per enemy killed", &PassiveStatTotals::lifeOnKill, false },
            { "gain ", "mana per enemy killed", &PassiveStatTotals::manaOnKill, false },
            { "gain armour equal to ", "of total strength requirements of equipped boots, gloves and helmet", &PassiveStatTotals::armourFromStrRequirementsPct },
        };
        if (line.starts_with("+") && ParseLeadingNumber(line, value, percent, tail) && !percent &&
            tail == "charm slot" && value >= 1.0 && value <= 3.0 && std::floor(value) == value) {
            out.additionalCharmSlots += static_cast<std::int32_t>(value);
            return true;
        }
        if (std::ranges::any_of(prefixed, applyPrefixed)) return true;
        if (line.starts_with("gain ") && ParseLeadingNumber(line.substr(5), value, percent, tail) && percent) {
            auto& gain = out.extraDamage;
            if (tail == "of cold damage as extra fire damage against frozen enemies" ||
                (out.choiceRules && tail == "of cold damage as extra fire damage against frozen targets"))
                gain.coldAsFireAgainstFrozenPct += value;
            else if (tail == "of physical damage as extra fire damage against heavy stunned enemies") gain.physicalAsFireAgainstHeavyStunnedPct += value;
            else if (tail == "of physical damage as extra cold damage against dazed enemies") gain.physicalAsColdAgainstDazedPct += value;
            else if (tail == "of physical damage as extra lightning damage against dazed enemies") gain.physicalAsLightningAgainstDazedPct += value;
            else if (tail == "of physical damage as extra cold damage against shocked enemies") gain.physicalAsColdAgainstShockedPct += value;
            else if (tail == "of physical damage as extra lightning damage against chilled enemies") gain.physicalAsLightningAgainstChilledPct += value;
            else tail = {};
            if (!tail.empty()) return true;
        }
        if (line.starts_with("maximum block chance is ") &&
            ParseLeadingNumber(line.substr(std::string_view("maximum block chance is ").size()), value, percent, tail) &&
            percent && tail.empty() && value > 0.0) {
            out.baseBlockCapOverridePct = value;
            return true;
        }
        if (line.starts_with("maximum chance to evade is ") &&
            ParseLeadingNumber(line.substr(std::string_view("maximum chance to evade is ").size()), value, percent, tail) &&
            percent && tail.empty()) {
            out.maximumEvadePct = std::min(out.maximumEvadePct, value);
            return true;
        }
        if (line.starts_with("maximum physical damage reduction is ") &&
            ParseLeadingNumber(line.substr(std::string_view("maximum physical damage reduction is ").size()), value, percent, tail) &&
            percent && tail.empty()) {
            out.maximumPhysicalReductionPct = std::min(out.maximumPhysicalReductionPct, value);
            return true;
        }
        if (line.starts_with("adds ") && ParseLeadingNumber(line.substr(5), value, percent, tail) &&
            !percent && tail.starts_with("to ")) {
            double maximum = 0.0;
            if (ParseLeadingNumber(tail.substr(3), maximum, percent, tail) && !percent &&
                value >= 0.0 && maximum >= value) {
                struct AddedAttackDamage
                {
                    std::string_view suffix;
                    Member minimum;
                    Member maximum;
                };
                static constexpr AddedAttackDamage attackDamage[]{
                    { "physical damage to attacks", &PassiveStatTotals::addedAttackPhysicalMin,
                        &PassiveStatTotals::addedAttackPhysicalMax },
                    { "fire damage to attacks", &PassiveStatTotals::addedAttackFireMin,
                        &PassiveStatTotals::addedAttackFireMax },
                    { "cold damage to attacks", &PassiveStatTotals::addedAttackColdMin,
                        &PassiveStatTotals::addedAttackColdMax },
                    { "lightning damage to attacks", &PassiveStatTotals::addedAttackLightningMin,
                        &PassiveStatTotals::addedAttackLightningMax },
                };
                for (const auto& damage : attackDamage) {
                    if (tail == damage.suffix) {
                        out.*damage.minimum += value;
                        out.*damage.maximum += maximum;
                        return true;
                    }
                }
            }
        }
        constexpr std::string_view damageNames[]{ "physical", "fire", "cold", "lightning", "chaos" };
        const auto indexOf = [&](std::string_view name) {
            return static_cast<std::size_t>(std::ranges::find(damageNames, name) - std::begin(damageNames));
        };
        for (const auto prefix : { std::string_view("damage penetrates "), std::string_view("attack damage penetrates ") }) {
            if (!line.starts_with(prefix) || !ParseLeadingNumber(line.substr(prefix.size()), value, percent, tail) ||
                !percent || value < 0.0) continue;
            const bool attack = prefix.starts_with("attack ");
            if (tail == "elemental resistances" || tail == "of enemy elemental resistances") {
                if (attack) out.attackElementalPenetrationPct += value;
                else {
                    for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning }) {
                        out.penetrationPct[static_cast<std::size_t>(type)] += value;
                    }
                }
                return true;
            }
            if (!attack && tail.ends_with(" resistance")) {
                const auto type = indexOf(tail.substr(0, tail.size() - std::string_view(" resistance").size()));
                if (type > 0 && type < std::size(damageNames)) {
                    out.penetrationPct[type] += value;
                    return true;
                }
            }
        }
        for (const auto prefix : { std::string_view("gain "), std::string_view("attacks gain "), std::string_view("spells gain ") }) {
            if (!line.starts_with(prefix) || !ParseLeadingNumber(line.substr(prefix.size()), value, percent, tail) ||
                !percent || value < 0.0 || !tail.starts_with("of ")) continue;
            tail.remove_prefix(3);
            const auto split = tail.find(" as extra ");
            if (split == std::string_view::npos) continue;
            const auto source = tail.substr(0, split);
            const auto target = tail.substr(split + std::string_view(" as extra ").size());
            if (prefix == "gain " && source == "damage" && target == "damage of a random element") {
                out.extraDamage.randomElementGainPct += value;
                return true;
            }
            if (!target.ends_with(" damage")) continue;
            const auto to = indexOf(target.substr(0, target.size() - std::string_view(" damage").size()));
            if (to == std::size(damageNames)) continue;
            if (source == "damage" && prefix == "attacks gain ") {
                out.extraDamage.attackGain[to] += value;
                return true;
            }
            if (source == "damage" && prefix == "spells gain ") {
                out.extraDamage.spellGain[to] += value;
                return true;
            }
            if (prefix != "gain ") continue;
            if (source == "damage" || source == "elemental damage") {
                for (std::size_t from = 0; from < std::size(damageNames); ++from) {
                    if (source == "damage" || (from >= static_cast<std::size_t>(DamageType::Fire) &&
                        from <= static_cast<std::size_t>(DamageType::Lightning))) out.extraDamage.gain[from][to] += value;
                }
                return true;
            }
            if (source.ends_with(" damage")) {
                const auto from = indexOf(source.substr(0, source.size() - std::string_view(" damage").size()));
                if (from != std::size(damageNames)) {
                    out.extraDamage.gain[from][to] += value;
                    return true;
                }
            }
        }
        for (const auto& [prefix, kind] : {
            std::pair{ std::string_view("ignites you inflict deal damage "), AilmentKind::Ignite },
            { std::string_view("bleeding you inflict deals damage "), AilmentKind::Bleed },
            { std::string_view("poisons you inflict deal damage "), AilmentKind::Poison }
        }) {
            if (kind == AilmentKind::Poison && !out.choiceRules) continue;
            if (line.starts_with(prefix) && ParseLeadingNumber(line.substr(prefix.size()), value, percent, tail) &&
                percent && tail == "faster") {
                out.ailments[static_cast<std::size_t>(kind)].damageFasterPct += value;
                return true;
            }
        }
        constexpr std::string_view damagingPrefix = "damaging ailments deal damage ";
        if (line.starts_with(damagingPrefix) && ParseLeadingNumber(line.substr(damagingPrefix.size()), value, percent, tail) &&
            percent && tail == "faster") {
            for (const auto kind : { AilmentKind::Ignite, AilmentKind::Bleed, AilmentKind::Poison }) {
                out.ailments[static_cast<std::size_t>(kind)].damageFasterPct += value;
            }
            return true;
        }

        // Shared vocabulary only where the current combat rules consume the result.
        PassiveStatTotals shared;
        if (!PassiveStatParser::ParseLine(line, shared) || shared.spellSuppressionChance != 0.0 || shared.spellSuppressionPrevent != 0.0 ||
            shared.acrobatics || shared.ironWill || shared.painAttunement || shared.elementalOverload ||
            shared.freezeChancePct != 0.0 || shared.resoluteTechnique || shared.unwaveringStance || shared.cannotEvade ||
            shared.chaosInoculation || shared.bloodMagic || shared.mindOverMatterRatio != 0.0) {
            return false;
        }
        return PassiveStatParser::ParseLine(line, out);
    }

    using PC = PassiveCondition;
    struct ConditionalSuffix
    {
        std::string_view suffix;
        PassivePredicate predicate;
        bool requiresChoiceRules = false;
    };
    static constexpr ConditionalSuffix kConditionalSuffixes[]{
            { " if you've killed a bleeding enemy recently", { PC::KilledBleeding, kRecentlySeconds }, true },
            { " if you've stunned an enemy with a two handed melee weapon recently", { PC::TwoHandStun, kRecentlySeconds }, true },
            { " if you've inflicted a damaging ailment in the past 8 seconds", { PC::InflictedDamaging, 8.0 }, true },
            { " for each enemy you've pinned in the past 8 seconds", { PC::RecentPinnedEnemies, kPinnedEnemyWindow }, true },
            { " for each enemy you've pinned in the past 8 seconds, up to 50%", { PC::RecentPinnedEnemies, kPinnedEnemyWindow }, true },
            { " per blinded enemy in your presence", { PC::BlindedNearby }, true },
            { " while you have arcane surge", { PC::ArcaneSurge } },
            { " if you have killed recently", { PC::Kill, kRecentlySeconds } },
            { " if you've killed recently", { PC::Kill, kRecentlySeconds } },
            { " if you have hit an enemy recently", { PC::Hit, kRecentlySeconds } },
            { " if you've been hit recently", { PC::IncomingHit, kRecentlySeconds } },
            { " if you have been hit recently", { PC::IncomingHit, kRecentlySeconds } },
            { " if you haven't been hit recently", { PC::IncomingHit, kRecentlySeconds, true } },
            { " if you've dealt a critical hit recently", { PC::Crit, kRecentlySeconds } },
            { " if you haven't dealt a critical hit recently", { PC::Crit, kRecentlySeconds, true } },
            { " if you've dealt a non-critical hit recently", { PC::NonCrit, kRecentlySeconds } },
            { " if you've hit an enemy with a melee attack recently", { PC::MeleeHit, kRecentlySeconds } },
            { " if you've dealt a melee hit in the past eight seconds", { PC::MeleeHit, 8.0 } },
            { " if you haven't been stunned recently", { PC::Stunned, kRecentlySeconds, true } },
            { " while on full life", { PC::FullLife } },
            { " for each time you've been stunned recently", { PC::RecentStuns } },
            { " if you've blocked recently", { PC::Block, kRecentlySeconds } },
            { " if you've pinned an enemy recently", { PC::PinEnemy, kRecentlySeconds } },
            { " if you've been stunned recently", { PC::Stunned, kRecentlySeconds } },
            { " if you have stunned an enemy recently", { PC::StunEnemy, kRecentlySeconds } },
            { " if you've triggered a skill recently", { PC::Trigger, kRecentlySeconds } },
            { " if you've ignited an enemy recently", { PC::IgniteEnemy, kRecentlySeconds } },
            { " if you've shocked an enemy recently", { PC::ShockEnemy, kRecentlySeconds } },
            { " if you have shocked an enemy recently", { PC::ShockEnemy, kRecentlySeconds } },
            { " if you've chilled an enemy recently", { PC::ChillEnemy, kRecentlySeconds } },
            { " when on full life", { PC::FullLife } },
            { " when not on full life", { PC::FullLife, 0, true } },
            { " while on low life", { PC::LowLife } },
            { " while on full mana", { PC::FullMana } },
            { " while not on low mana", { PC::LowMana, 0, true } },
            { " while on full energy shield", { PC::FullEs } },
            { " while you have energy shield", { PC::HasEs } },
            { " while bleeding", { PC::Bleeding } },
            { " while shocked", { PC::Shocked } },
            { " while ignited", { PC::Ignited } },
            { " while chilled", { PC::Chilled } },
            { " while frozen", { PC::Frozen } },
            { " while sprinting", { PC::Sprinting } },
            { " while holding a shield", { PC::Shield } },
            { " while channelling", { PC::Channel } },
            { " while leeching", { PC::Leeching } },
            { " while leeching life", { PC::LeechingLife } },
            { " while your companion is in your presence", { PC::Companion } },
            { " while you have an ally in your presence", { PC::Ally } },
            { " while a rare or unique enemy is in your presence", { PC::RareNearby } },
            { " while a single rare or unique enemy is in your presence", { PC::SingleRareNearby } },
            { " if you've consumed an endurance charge recently", { PC::ConsumedEndurance, kRecentlySeconds } },
            { " if you've consumed a frenzy charge recently", { PC::ConsumedFrenzy, kRecentlySeconds } },
            { " if you've consumed a power charge recently", { PC::ConsumedPower, kRecentlySeconds } },
            // 1.0 checks the last actual consumption. The separate four-second
            // per-charge counter and other Recently conditions keep their rules.
            { " if you've consumed an endurance charge in the past 8 seconds", { PC::ConsumedEndurance, 8.0 }, true },
            { " if you've consumed a frenzy charge in the past 8 seconds", { PC::ConsumedFrenzy, 8.0 }, true },
            { " if you've consumed a power charge in the past 8 seconds", { PC::ConsumedPower, 8.0 }, true },
            { " if you've gained a power charge recently", { PC::GainedPower, kRecentlySeconds } },
            { " if you have collected a remnant recently", { PC::CollectedRemnant, kRecentlySeconds } },
            { " if you have consumed an elemental infusion recently", { PC::ConsumedInfusion, kRecentlySeconds }, true },
            { " per endurance charge consumed recently", { PC::RecentEnduranceConsumed } },
            { " if you've attacked recently", { PC::Attacked, kRecentlySeconds } },
            { " if you haven't attacked recently", { PC::Attacked, kRecentlySeconds, true } },
            { " if you've cast a spell recently", { PC::Cast, kRecentlySeconds } },
            { " if you've blocked with a raised shield recently", { PC::ShieldBlock, kRecentlySeconds } },
            { " if you've blocked a hit with a blocking skill recently", { PC::ShieldBlock, kRecentlySeconds }, true },
            { " for each time you've blocked in the past 10 seconds", { PC::RecentBlocks, kBlockCountWindow } },
            { " for each different spell you've cast in the last eight seconds", { PC::DifferentSpells, kDifferentSpellWindow } },
            { " while on low energy shield", { PC::LowEs } },
            { " while affected by any damaging ailment", { PC::DamagingAilment } },
            { " while affected by a herald", { PC::Herald } },
            { " while dual wielding", { PC::DualWield } },
            { " while surrounded", { PC::Surrounded } },
            { " against enemies that are on low life", { PC::TargetLow } },
            { " against enemies that are on full life", { PC::TargetFull } },
            { " against rare or unique enemies", { PC::TargetRare } },
            { " against rare and unique enemies", { PC::TargetRare } },
            { " against chilled enemies", { PC::TargetChilled } },
            { " against shocked enemies", { PC::TargetShocked } },
            { " against bleeding enemies", { PC::TargetBleeding } },
            { " against poisoned enemies", { PC::TargetPoisoned } },
            { " against enemies that are not poisoned", { PC::TargetPoisoned, 0, true } },
            { " against heavy stunned enemies", { PC::TargetHeavyStunned } },
            { " against blinded enemies", { PC::TargetBlinded } },
            { " against dazed enemies", { PC::TargetDazed } },
            { " against hindered enemies", { PC::TargetHindered } },
            { " against maimed enemies", { PC::TargetMaimed } },
            { " against pinned enemies", { PC::TargetPinned } },
            { " against enemies with fully broken armour", { PC::TargetFullyBroken } },
            { " against enemies affected by incision", { PC::TargetIncision } },
            { " against immobilised enemies", { PC::TargetImmobilised } },
            { " against undead enemies", { PC::TargetUndead } },
            { " against demons", { PC::TargetDemon } },
            { " against humanoids", { PC::TargetHumanoid } },
            { " against beasts", { PC::TargetBeast } },
    };

    bool PassiveStatTotals::AddScaled(PC source, const PassiveStatTotals& bonus, double count)
    {
        using Field = double PassiveStatTotals::*;
        struct Entry { PC source; Field stat; };
        static constexpr Entry supported[]{
            {PC::RecentStuns, &PassiveStatTotals::stunThresholdIncPct},
            {PC::RecentIncomingHits, &PassiveStatTotals::stunThresholdIncPct},
            {PC::PerStrength, &PassiveStatTotals::flatStunThreshold},
            {PC::PerDexterity, &PassiveStatTotals::flatStunThreshold},
            {PC::PerStrength, &PassiveStatTotals::incGlobalDamagePct},
            {PC::PerStrength, &PassiveStatTotals::incSpellDamagePct},
            {PC::PerDexterity, &PassiveStatTotals::incAttackSpeedPct},
            {PC::PerDexterity, &PassiveStatTotals::flatLife},
            {PC::PerIntelligence, &PassiveStatTotals::incEvasionPct},
            {PC::PerLowestAttribute, &PassiveStatTotals::incGlobalDamagePct},
            {PC::PerMaxMana, &PassiveStatTotals::incSpellDamagePct},
            {PC::PerMaxLife, &PassiveStatTotals::flatMana},
            {PC::PerMaxLife, &PassiveStatTotals::flatEnergyShield},
            {PC::PerMaxLife, &PassiveStatTotals::flatSpirit},
            {PC::PerCurrentLife, &PassiveStatTotals::globalCritBonusIncPct},
            {PC::DifferentSpells, &PassiveStatTotals::incCastSpeedPct},
            {PC::DifferentNonInstantSpells, &PassiveStatTotals::incAttackDamagePct},
            {PC::RecentIgnitedEnemies, &PassiveStatTotals::attackAreaIncPct},
            {PC::RecentFrozenEnemies, &PassiveStatTotals::skillDurationIncPct},
            {PC::RecentBlocks, &PassiveStatTotals::incMovementSpeedPct},
            {PC::RecentEnduranceConsumed, &PassiveStatTotals::incFireDamagePct},
            {PC::RecentPinnedEnemies, &PassiveStatTotals::globalCritBonusIncPct},
            {PC::BlindedNearby, &PassiveStatTotals::incPhysicalDamagePct},
            {PC::RecentKills, &PassiveStatTotals::swordSpeedIncPct},
            {PC::RecentKills, &PassiveStatTotals::swordAreaIncPct},
            {PC::PerRage, &PassiveStatTotals::incPhysicalDamagePct},
            {PC::PerRage, &PassiveStatTotals::incFireDamagePct},
            {PC::PerRage, &PassiveStatTotals::incArmourPct},
            {PC::PerRage, &PassiveStatTotals::incEvasionPct},
            {PC::PerRage, &PassiveStatTotals::incSpellDamagePct},
            {PC::PerRage, &PassiveStatTotals::stunThresholdIncPct},
            {PC::PerRage, &PassiveStatTotals::rageSpellDamageMorePct}
        };
        bool matched = false;
        for (const auto& entry : supported) {
            if (source == entry.source && bonus.*entry.stat != 0.0) {
                // 1.0 stat_descriptions.csd includes the 50% cap omitted by PoB 0.25.0.
                const double increase = count * (bonus.*entry.stat);
                this->*entry.stat += source == PC::RecentPinnedEnemies ? std::min(50.0, increase) : increase;
                matched = true;
            }
        }
        if (source == PC::RecentEnduranceConsumed) {
            for (std::size_t i = 0; i < extraDamage.gain.size(); ++i) {
                for (std::size_t j = 0; j < extraDamage.gain[i].size(); ++j) {
                    extraDamage.gain[i][j] += count * bonus.extraDamage.gain[i][j];
                    matched |= bonus.extraDamage.gain[i][j] != 0.0;
                }
            }
        }
        return matched;
    }

    bool PassiveStatParser::ParsePoe2Line(std::string_view statLine, PassiveStatTotals& out, bool keystone, std::uint32_t node)
    {
        const auto normalized = ToLowerAscii(Trim(statLine));
        std::string_view line = normalized;
        if (out.choiceRules && (!node || InFirstPassiveBatch(node))) {
            if (ParseTotemPassive(line, out, keystone) ||
                ParseStormPassive(line, out, keystone) ||
                ParseWeaponPassive(line, out, keystone) ||
                ParseEquipmentPassive(line, out, keystone) ||
                ParseAllyPassive(line, out, keystone) ||
                ParseGuardPassive(line, out, keystone)) return true;
        }
        if (ParsePoe2Effect(statLine, out, keystone)) return true;
        if (keystone) return false;
        if (line.starts_with("every ")) {
            constexpr std::string_view separator = "rage also grants ";
            line.remove_prefix(std::string_view("every ").size());
            double stacks = 1.0;
            bool percent;
            if (!line.starts_with(separator) && (!ParseLeadingNumber(line, stacks, percent, line) || percent || stacks <= 0)) return false;
            if (!line.starts_with(separator)) return false;
            line.remove_prefix(separator.size());
            PassiveStatTotals bonus;
            double more;
            std::string_view tail;
            if (ParseLeadingNumber(line, more, percent, tail) && percent && tail == "more spell damage") {
                bonus.rageSpellDamageMorePct = more;
            } else if (!ParsePoe2Effect(line, bonus, false)) {
                return false;
            }
            PassiveStatTotals applied;
            if (!applied.AddScaled(PC::PerRage, bonus, 1.0) || Describe(applied) != Describe(bonus)) return false;
            auto groups = out.conditional ? std::make_shared<ConditionalPassives>(*out.conditional) :
                std::make_shared<ConditionalPassives>();
            groups->groups[{PC::PerRage, stacks}].Merge(bonus);
            out.conditional = std::move(groups);
            return true;
        }
        constexpr std::string_view allies = "allies in your presence deal ";
        PassiveStatTotals bonus;
        if (line.starts_with(allies)) {
            if (!ParsePoe2Effect(line.substr(allies.size()), bonus, false) || !bonus.incGlobalDamagePct) return false;
            out.allyPresenceDamageIncPct += bonus.incGlobalDamagePct;
            return true;
        }
        if (line == "bleeding you inflict on pinned enemies is aggravated")
            line = "bleeding you inflict is aggravated against pinned enemies";
        std::optional<PassivePredicate> predicate;
        constexpr std::string_view stunMaces = " against heavy stunned enemies with maces";
        const bool withMaces = line.ends_with(stunMaces);
        if (withMaces) {
            predicate = PassivePredicate{PC::TargetHeavyStunned};
            line.remove_suffix(stunMaces.size());
        }
        for (const auto& entry : kConditionalSuffixes) {
            if (!line.ends_with(entry.suffix)) continue;
            if (entry.requiresChoiceRules && !out.choiceRules) return false;
            predicate = entry.predicate;
            line.remove_suffix(entry.suffix.size());
            break;
        }
        for (const auto [phrase, filter] : {std::pair{" against enemies within ", DistanceFilter::Within},
                std::pair{" against enemies further than ", DistanceFilter::Further}}) {
            const auto pos = line.find(phrase);
            if (predicate || pos == line.npos) continue;
            bool percent;
            double metres;
            std::string_view unit;
            if (!ParseLeadingNumber(line.substr(pos + std::string_view(phrase).size()), metres, percent, unit) ||
                percent || metres <= 0 || (unit != "metres" && unit != "m")) return false;
            predicate = PassivePredicate{PC::TargetDistance, metres, false, filter};
            line = line.substr(0, pos);
        }
        constexpr std::string_view killCount = " per enemy killed recently, up to a maximum of ";
        constexpr std::string_view swordArea = "sword skills have ";
        double perKill = 0.0;
        if (const auto pos = line.find(killCount); !predicate && pos != line.npos) {
            double cap;
            bool percent;
            std::string_view tail;
            const auto stat = line.substr(0, pos);
            const bool area = stat.starts_with(swordArea);
            if (!out.choiceRules || !ParseLeadingNumber(stat.substr(area ? swordArea.size() : 0), perKill, percent, tail) ||
                !percent || perKill <= 0 || tail != (area ? "increased area of effect" : "increased attack speed with swords") ||
                !ParseLeadingNumber(line.substr(pos + killCount.size()), cap, percent, tail) || !percent || !tail.empty() || cap <= 0)
                return false;
            predicate = PassivePredicate{PC::RecentKills, cap / perKill};
            line = stat;
        }
        constexpr std::string_view hitCount = " for each time you've been hit by an enemy recently, up to ";
        if (const auto pos = line.find(hitCount); !predicate && pos != line.npos) {
            double perHit, cap;
            bool percent;
            std::string_view tail;
            if (!ParseLeadingNumber(line.substr(0, pos), perHit, percent, tail) || !percent ||
                tail != "increased stun threshold" || perHit <= 0 ||
                !ParseLeadingNumber(line.substr(pos + hitCount.size()), cap, percent, tail) || !percent || !tail.empty() || cap <= 0)
                return false;
            predicate = PassivePredicate{PC::RecentIncomingHits, cap / perHit};
            line = line.substr(0, pos);
        }
        constexpr std::string_view rechargeWindow = " if energy shield recharge has started in the past ";
        constexpr std::string_view criticalWindow = " if you've dealt a critical hit in the past ";
        if (!predicate && line.ends_with(" seconds")) {
            const auto window = line.find(rechargeWindow) != line.npos ? rechargeWindow : criticalWindow;
            const auto pos = line.find(window);
            if (pos == line.npos) return false;
            double seconds;
            bool percent;
            std::string_view tail;
            if (!ParseLeadingNumber(line.substr(pos + window.size()), seconds, percent, tail) ||
                percent || tail != "seconds" || seconds <= 0) return false;
            predicate = PassivePredicate{ window == rechargeWindow ? PC::RechargeStart : PC::Crit, seconds };
            line = line.substr(0, pos);
        }
        std::string recovery;
        if (!predicate && line.starts_with("regenerate ") && line.ends_with(" when stunned")) {
            const auto pos = line.find(" of maximum life over ");
            if (pos == line.npos) return false;
            double percentLife, duration;
            bool percent;
            std::string_view tail;
            if (!ParseLeadingNumber(line.substr(std::string_view("regenerate ").size()), percentLife, percent, tail) ||
                !percent || percentLife <= 0 || !tail.starts_with("of maximum life over ")) return false;
            if (!ParseLeadingNumber(line.substr(pos + std::string_view(" of maximum life over ").size()), duration, percent, tail) ||
                percent || duration <= 0 || (tail != "second when stunned" && tail != "seconds when stunned")) return false;
            recovery = "regenerate " + std::to_string(percentLife / duration) + "% of maximum life per second";
            line = recovery;
            predicate = PassivePredicate{ PC::Stunned, duration };
        }
        if (!predicate) {
            const auto pos = line.find(" per ");
            if (pos == line.npos) return false;
            bool percent;
            double step;
            std::string_view source;
            source = line.substr(pos + 5);
            step = 1;
            if (!(line.substr(0, pos).ends_with(" to stun threshold") && (source == "strength" || source == "dexterity")) &&
                (!ParseLeadingNumber(source, step, percent, source) || percent || step <= 0)) return false;
            const auto kind = source == "strength" ? PC::PerStrength : source == "dexterity" ? PC::PerDexterity :
                source == "intelligence" ? PC::PerIntelligence : source == "of your lowest attribute" ? PC::PerLowestAttribute :
                source == "maximum life" ? PC::PerMaxLife : source == "current life" ? PC::PerCurrentLife :
                source == "maximum mana" ? PC::PerMaxMana : PC::Count;
            if (kind == PC::Count) return false;
            predicate = PassivePredicate{kind, step};
            line = line.substr(0, pos);
        }
        const bool hitsOnly = line.ends_with(" damage with hits");
        if (hitsOnly) line.remove_suffix(std::string_view(" with hits").size());
        double more;
        bool percent;
        std::string_view tail;
        const bool crusade = out.choiceRules && !withMaces && !hitsOnly &&
            (predicate->kind == PC::SingleRareNearby || predicate->kind == PC::Surrounded);
        if (predicate->kind == PC::CollectedRemnant) {
            if (!out.choiceRules || withMaces || hitsOnly) return false;
            if (line == "regenerate 2% of maximum life per second") bonus.percentLifeRegen = 2;
            else if (line == "regenerate 2% of maximum mana per second") bonus.percentManaRegen = 2;
            else return false;
        }
        else if (predicate->kind == PC::RecentKills) {
            if (line.starts_with(swordArea)) bonus.swordAreaIncPct = perKill;
            else bonus.swordSpeedIncPct = perKill;
        }
        else if (crusade && line == "15% more damage") bonus.crusadeDamage = true;
        else if (crusade && line == "15% less damage taken") bonus.crusadeProtection = true;
        else if (predicate->kind == PC::TargetPinned && line == "bleeding you inflict is aggravated")
            bonus.alwaysAggravateBleed = true;
        else if (predicate->kind == PC::TargetHeavyStunned && ParseLeadingNumber(line, more, percent, tail) && percent && tail == "more damage")
            (withMaces ? bonus.heavyStunMaceDamageMore : bonus.heavyStunDamageMore) *= std::max(0.0, 1.0 + more / 100.0);
        else if (withMaces || !ParsePoe2Effect(line, bonus, false)) return false;
        if (hitsOnly && bonus.projectileDamageIncPct != 0.0) {
            bonus.projectileHitDamageIncPct = std::exchange(bonus.projectileDamageIncPct, 0.0);
        }
        if (predicate->kind == PC::TargetDistance &&
            !(bonus.dazeChancePct || bonus.stunBuildupIncPct || bonus.projectileHitDamageIncPct)) return false;
        const bool scaled = predicate->kind >= PC::PerStrength;
        if (scaled) {
            // A compound effect must be accounted for in full before it can be accepted.
            PassiveStatTotals applied;
            if (!applied.AddScaled(predicate->kind, bonus, 1) || Describe(applied) != Describe(bonus)) return false;
        }
        const bool target = !scaled && predicate->kind >= PC::TargetLow;
        const bool targetAilment = bonus.alwaysAggravateBleed || bonus.poisonChancePct || bonus.incAilmentChancePct || bonus.stunBuildupIncPct ||
            bonus.dazeChancePct || bonus.attackMaimChancePct || bonus.ailments[static_cast<std::size_t>(AilmentKind::Bleed)].magnitudeIncPct;
        if (target && !(bonus.heavyStunDamageMore != 1.0 || bonus.heavyStunMaceDamageMore != 1.0 || bonus.projectileDamageIncPct || bonus.projectileHitDamageIncPct || bonus.incGlobalDamagePct || bonus.incAttackDamagePct || bonus.incMeleeDamagePct ||
            targetAilment)) return false;
        if (hitsOnly) {
            bonus.hitDamageIncPct = bonus.incGlobalDamagePct;
            bonus.incGlobalDamagePct = 0;
        }
        if (hitsOnly && !target) return false;
        auto groups = out.conditional ? std::make_shared<ConditionalPassives>(*out.conditional) :
            std::make_shared<ConditionalPassives>();
        groups->needsTargetTraits |= predicate->kind == PC::TargetRare || (predicate->kind >= PC::TargetUndead && predicate->kind <= PC::TargetBeast);
        groups->groups[*predicate].Merge(bonus);
        groups->hasTargetAilments |= target && targetAilment;
        groups->hasTargetDamage |= target && (bonus.heavyStunDamageMore != 1.0 || bonus.heavyStunMaceDamageMore != 1.0 || bonus.projectileDamageIncPct || bonus.projectileHitDamageIncPct || bonus.hitDamageIncPct || bonus.incGlobalDamagePct || bonus.incAttackDamagePct || bonus.incMeleeDamagePct);
        out.conditional = std::move(groups);
        return true;
    }

    bool PassiveStatParser::IsPoe2Drawback(std::string_view statLine)
    {
        const auto normalized = ToLowerAscii(Trim(statLine));
        const std::string_view line = normalized;
        if (line.starts_with("lose ") || line.starts_with("you lose ") ||
            line.starts_with("reserves ") || line.starts_with("you have no ") || line.starts_with("no inherent ") ||
            line.ends_with("are reflected back to you") ||
            line == "blind you inflict with hits against enemies is also applied to you" ||
            line == "cannot inflict non-necrotic poison on targets already inflicted with non-necrotic poison" ||
            (line.starts_with("sand disks have ") && line.ends_with("% reduced area of effect")) ||
            (line.starts_with("skills have +") && line.ends_with(" to rage cost")) ||
            line == "your aura buffs do not affect allies" ||
            line == "energy shield does not recharge" ||
            line == "skills gain a base life cost equal to base mana cost" ||
            line.starts_with("maximum chance to evade is ") || line.starts_with("maximum physical damage reduction is ") ||
            line.starts_with("maximum block chance is ")) {
            return true;
        }

        double value = 0.0;
        bool percent = false;
        std::string_view tail;
        if (line.starts_with("you take ")) {
            return ParseLeadingNumber(line.substr(std::string_view("you take ").size()), value, percent, tail) &&
                value > 0.0 && percent && tail == "of damage from blocked hits";
        }
        if (!ParseLeadingNumber(line, value, percent, tail) || !percent) return false;
        if (value < 0.0) return tail == "to all elemental resistances" || tail == "to chaos resistance";
        if (value == 0.0) return false;
        if (tail == "increased life cost of skills" || tail == "increased mana cost of skills" ||
            tail == "more mana cost of skills if you have no energy shield" ||
            tail.starts_with("of damage taken bypasses energy shield") ||
            tail.starts_with("increased damage taken") ||
            tail == "increased movement speed penalty from using skills while moving" ||
            tail.starts_with("increased penalty to accuracy rating")) {
            return true;
        }
        const bool reduced = tail.starts_with("reduced ");
        if (!reduced && !tail.starts_with("less ")) return false;
        const auto stat = tail.substr(reduced ? 8 : 5);
        return stat.starts_with("accuracy rating") || stat.starts_with("evasion rating") || stat.starts_with("attack speed") ||
            stat.starts_with("cast speed") || stat.starts_with("mana regeneration rate") ||
            stat.starts_with("life regeneration rate") || stat.starts_with("presence area of effect") ||
            stat.starts_with("light radius") || stat == "knockback distance for blocked hits" ||
            stat == "sand disk travel distance" ||
            stat == "maximum life" || stat == "maximum mana" || stat == "maximum energy shield" ||
            stat == "skill speed" || stat == "movement speed" || stat == "poison duration" ||
            stat == "magnitude of poison you inflict" || stat == "freeze duration on enemies";
    }

    bool PassiveStatParser::LeavesOnlyPoe2Drawbacks(std::span<const std::string> lines, bool choiceRules, std::uint32_t node)
    {
        std::size_t drawbacks = 0;
        for (const auto& line : lines) {
            PassiveStatTotals probe;
            probe.choiceRules = choiceRules;
            if (!ParsePoe2Line(line, probe, false, node)) continue;
            if (!IsPoe2Drawback(line)) return false;
            ++drawbacks;
        }
        return drawbacks > 0 && drawbacks < lines.size();
    }

    std::string_view PassiveStatParser::UnimplementedPoe2ManaRegenReplacement(std::span<const std::string> lines, bool choiceRules, std::uint32_t node)
    {
        if (lines.size() < 2) return {};
        bool disablesNativeRegen = false;
        std::string_view replacement;
        for (const auto& line : lines) {
            const auto normalized = ToLowerAscii(Trim(line));
            if (normalized == "no inherent mana regeneration") disablesNativeRegen = true;
            if (normalized.starts_with("regenerate mana equal to ")) {
                PassiveStatTotals probe;
                probe.choiceRules = choiceRules;
                if (!ParsePoe2Line(line, probe, false, node)) replacement = line;
            }
        }
        return disablesNativeRegen ? replacement : std::string_view{};
    }

    enum class StatMerge { Add, Multiply, Minimum, Override, ClampedRatio };

    // Keep scalar coverage for merging and diagnostics in one list. Provenance and
    // line counts are merged separately because they are internal metadata.
    template <class Visitor>
    static void VisitPassiveScalars(Visitor visit)
    {
#define MAP_STAT(name) visit(#name, &PassiveStatTotals::name, StatMerge::Add)
#define MAP_STAT_AS(name, merge) visit(#name, &PassiveStatTotals::name, StatMerge::merge)
        MAP_STAT(flatStr);
        MAP_STAT(flatDex);
        MAP_STAT(flatInt);
        MAP_STAT(incStrPct);
        MAP_STAT(incDexPct);
        MAP_STAT(incIntPct);
        MAP_STAT(flatLife);
        MAP_STAT(incLifePct);
        MAP_STAT_AS(moreLifeMult, Multiply);
        MAP_STAT_AS(moreManaMult, Multiply);
        MAP_STAT(flatMana);
        MAP_STAT(incManaPct);
        MAP_STAT(flatEnergyShield);
        MAP_STAT(incEnergyShieldPct);
        MAP_STAT(incEsRechargeRatePct);
        MAP_STAT(fasterEsRechargeStartPct);
        MAP_STAT(flatArmour);
        MAP_STAT(incArmourPct);
        MAP_STAT(flatEvasion);
        MAP_STAT(incEvasionPct);
        MAP_STAT(incArmourAndEvasionPct);
        MAP_STAT(fireResist);
        MAP_STAT(coldResist);
        MAP_STAT(lightningResist);
        MAP_STAT(chaosResist);
        MAP_STAT(maxFireResistBonus);
        MAP_STAT(maxColdResistBonus);
        MAP_STAT(maxLightningResistBonus);
        MAP_STAT(maxChaosResistBonus);
        MAP_STAT(physDamageReduction);
        MAP_STAT(attackBlockChance);
        MAP_STAT(attackBlockMaxBonusPct);
        MAP_STAT(spellBlockChance);
        MAP_STAT(spellBlockMaxBonusPct);
        MAP_STAT(spellSuppressionChance);
        MAP_STAT(spellSuppressionPrevent);
        MAP_STAT(incGlobalDamagePct);
        MAP_STAT(incPhysicalDamagePct);
        MAP_STAT(incMeleeDamagePct);
        MAP_STAT(incMeleePhysicalDamagePct);
        MAP_STAT(incAttackDamagePct);
        MAP_STAT(incPhysicalAttackDamagePct);
        MAP_STAT(incPhysicalSpellDamagePct);
        MAP_STAT(incElementalDamagePct);
        MAP_STAT(incElementalAttackDamagePct);
        MAP_STAT(incFireDamagePct);
        MAP_STAT(incColdDamagePct);
        MAP_STAT(incLightningDamagePct);
        MAP_STAT(incChaosDamagePct);
        MAP_STAT(incSpellDamagePct);
        MAP_STAT(spellDamageMorePct);
        MAP_STAT(incAreaDamagePct);
        MAP_STAT(incAttackSpeedPct);
        MAP_STAT(attackSpeedPer20DexUpTo12Pct);
        MAP_STAT(incMeleeAttackSpeedPct);
        MAP_STAT(incCastSpeedPct);
        MAP_STAT(incGlobalCritChancePct);
        MAP_STAT(incAttackCritChancePct);
        MAP_STAT(incMeleeCritChancePct);
        MAP_STAT(incSpellCritChancePct);
        MAP_STAT(globalCritMultiplierPct);
        MAP_STAT(meleeCritMultiplierPct);
        MAP_STAT(spellCritMultiplierPct);
        MAP_STAT(incAreaOfEffectPct);
        MAP_STAT(reducedManaCostPct);
        MAP_STAT(costEfficiencyPct);
        MAP_STAT(attackCostEfficiencyPct);
        MAP_STAT(spellCostEfficiencyPct);
        MAP_STAT(manaCostEfficiencyPct);
        MAP_STAT(manaAttackCostEfficiencyPct);
        MAP_STAT(manaSpellCostEfficiencyPct);
        MAP_STAT(lifeCostEfficiencyPct);
        MAP_STAT(igniteChancePct);
        MAP_STAT(freezeChancePct);
        MAP_STAT(shockChancePct);
        MAP_STAT(bleedChancePct);
        MAP_STAT(poisonChancePct);
        MAP_STAT(additionalPoisonStacks);
        MAP_STAT(attackIgniteChancePct);
        MAP_STAT(attackBleedChancePct);
        MAP_STAT(attackPoisonChancePct);
        MAP_STAT(spellPoisonChancePct);
        MAP_STAT(maxEnduranceBonus);
        MAP_STAT(maxFrenzyBonus);
        MAP_STAT(maxPowerBonus);
        MAP_STAT(bloodMagic);
        MAP_STAT(chaosInoculation);
        MAP_STAT(resoluteTechnique);
        MAP_STAT(ironReflexes);
        MAP_STAT(unwaveringStance);
        MAP_STAT(cannotEvade);
        MAP_STAT(acrobatics);
        MAP_STAT_AS(mindOverMatterRatio, ClampedRatio);
        MAP_STAT(elementalOverload);
        MAP_STAT(painAttunement);
        MAP_STAT(indomitableWill);
        MAP_STAT(chaosCanIgnite);
        MAP_STAT(chaosCanFreeze);
        MAP_STAT(chaosCanShock);
        MAP_STAT(unravelling);
        MAP_STAT(farShot);
        MAP_STAT(pointBlank);
        MAP_STAT(delayHitLifeLoss);
        MAP_STAT(lessRageEffect);
        MAP_STAT(overflowLifeLeech);
        MAP_STAT(lessLeechAtFullLife);
        MAP_STAT(deflectAfterGap);
        MAP_STAT(frenzyAfterDeflectGap);
        MAP_STAT(painAttunementOnHit);
        MAP_STAT(painAttunementCritPenalty);
        MAP_STAT(witheredAffectsChaosHits);
        MAP_STAT(cannotDealDamageOverTime);
        MAP_STAT(ironWill);
        MAP_STAT_AS(convertToFirePct, Override);
        MAP_STAT(dealOnlyFire);
        MAP_STAT_AS(convertFireSpellToChaosPct, Override);
        MAP_STAT(chaosFireSpellIgniteMagnitude);
        MAP_STAT(fireSpellIgniteDealsChaos);
        MAP_STAT(chaosAndBleedImmune);
        MAP_STAT(bleedImmune);
        MAP_STAT_AS(moreOneHandEmptyOffHandSpeedPct, Override);
        MAP_STAT_AS(convertEsToManaPct, Override);
        MAP_STAT(convertLifeToEsPct);
        MAP_STAT_AS(moreManaCostMult, Multiply);
        MAP_STAT(unluckyEvade);
        MAP_STAT(luckyDeflect);
        MAP_STAT_AS(manaRecoveryMult, Multiply);
        MAP_STAT_AS(fullLifeCritBonusMult, Multiply);
        MAP_STAT_AS(lowLifeCritBonusMult, Multiply);
        MAP_STAT(excessLifeRegenToEs);
        MAP_STAT(esCannotRecharge);
        MAP_STAT(alwaysAggravateBleed);
        MAP_STAT_AS(bleedBaseDuration, Override);
        MAP_STAT_AS(bleedMagnitudeMult, Multiply);
        MAP_STAT(flatLifeRegen);
        MAP_STAT(percentLifeRegen);
        MAP_STAT(incLifeRegenPct);
        MAP_STAT(incLifeRecoveryPct);
        MAP_STAT(flatManaRegen);
        MAP_STAT(percentManaRegen);
        MAP_STAT(incManaRegenPct);
        MAP_STAT(incManaRecoveryPct);
        MAP_STAT(incBlockChancePct);
        MAP_STAT(flatDeflection);
        MAP_STAT(incDeflectionPct);
        MAP_STAT(evasionAsDeflectionPct);
        MAP_STAT(deflectReductionBonusPct);
        MAP_STAT(evasionAsExtraArmourPct);
        MAP_STAT(globalCritBonusIncPct);
        MAP_STAT(critBonusVsStunnedPct);
        MAP_STAT(critBonusVsBleedingPct);
        MAP_STAT(critBonusVsLowLifePct);
        MAP_STAT(critBonusVsFullyBrokenPct);
        MAP_STAT(critBonusOpeningPct);
        MAP_STAT(lifePerOpeningBlow);
        MAP_STAT(manaLeechFasterPct);
        MAP_STAT(blindEnemyCritReductionPct);
        MAP_STAT_AS(intimidateOnImmobiliseSeconds, Override);
        MAP_STAT_AS(intimidateWhenHitSeconds, Override);
        MAP_STAT(physicalAsExtraVsPinnedPct);
        MAP_STAT(blindImmuneAtFullLife);
        MAP_STAT(blindImmune);
        MAP_STAT(stolenSight);
        MAP_STAT(swordAreaIncPct);
        MAP_STAT(swordSpeedIncPct);
        MAP_STAT(attackCritBonusIncPct);
        MAP_STAT(spellCritBonusIncPct);
        MAP_STAT(baseAttackCritPct);
        MAP_STAT(baseGlobalCritPct);
        MAP_STAT(attackAreaIncPct);
        MAP_STAT(sandDiskAreaIncPct);
        MAP_STAT(buriedBladeLimitBonus);
        MAP_STAT(damageWithBladeIncPct);
        MAP_STAT(damageWithFiveBladesIncPct);
        MAP_STAT(lightningWithFiveBladesIncPct);
        MAP_STAT(rageOnMeleeWithBlade);
        MAP_STAT(rageEffectPerBladeIncPct);
        MAP_STAT(shockEffectPerBladeIncPct);
        MAP_STAT(spellAreaIncPct);
        MAP_STAT(attackAreaDamageIncPct);
        MAP_STAT(spellAreaDamageIncPct);
        MAP_STAT(projectileDamageIncPct);
        MAP_STAT(projectileHitDamageIncPct);
        MAP_STAT(projectileHitDamagePerPiercePct);
        MAP_STAT(openingBlowDamageIncPct);
        MAP_STAT(boltSpeedIncPct);
        MAP_STAT(projectileSpeedIncreasesBowDamage);
        MAP_STAT(bowExtraArrowChancePct);
        MAP_STAT(bowExtraPierce);
        MAP_STAT(metaEnergyGainIncPct);
        MAP_STAT(spiritReservationEfficiencyPct);
        MAP_STAT(metaReservationEfficiencyPct);
        MAP_STAT(immobilisationBuildupIncPct);
        MAP_STAT(coldResistReductionWhileFrozenPct);
        MAP_STAT(fireResistReductionWhileIgnitedPct);
        MAP_STAT(metaHalfEnergyRefundChancePct);
        MAP_STAT(charmChargesGainIncPct);
        MAP_STAT(charmChargesUsedRedPct);
        MAP_STAT(charmEffectIncPct);
        MAP_STAT(charmDurationIncPct);
        MAP_STAT(charmFreeUseChancePct);
        MAP_STAT(charmManaRecoveryPct);
        MAP_STAT(charmChargeRegenPerSec);
        MAP_STAT(charmEffectPerEmptySlotIncPct);
        MAP_STAT(incomingBleedDurationRedPct);
        MAP_STAT(incomingIgniteDurationRedPct);
        MAP_STAT(incomingFreezeDurationRedPct);
        MAP_STAT(incomingShockDurationRedPct);
        MAP_STAT(incomingBleedMagnitudeRedPct);
        MAP_STAT(incomingChillEffectRedPct);
        MAP_STAT(incomingNonDamagingAilmentEffectRedPct);
        MAP_STAT(debuffExpiryFasterPct);
        MAP_STAT(incomingSlowPotencyRedPct);
        MAP_STAT(critBleedMagnitudeIncPct);
        MAP_STAT(critShockMagnitudeIncPct);
        MAP_STAT(critDamagingAilmentMagnitudeIncPct);
        MAP_STAT(critNonDamagingAilmentMagnitudeIncPct);
        MAP_STAT(critAttackBleedChancePct);
        MAP_STAT(lifeOnBlock);
        MAP_STAT(manaOnBlock);
        MAP_STAT(aftershockChancePct);
        MAP_STAT(maceAftershockChancePct);
        MAP_STAT(empoweredSlamAftershockChancePct);
        MAP_STAT(slamJaggedGroundChancePct);
        MAP_STAT(reckoningWhenHit);
        MAP_STAT(temporaryMinionLimit);
        MAP_STAT(accuracyFromIntelligence);
        MAP_STAT(gloryWhenHit);
        MAP_STAT(gloryOnKill);
        MAP_STAT(gloryOnWarcry);
        MAP_STAT(offeringEffectIncPct);
        MAP_STAT(additionalMarks);
        MAP_STAT(markEffectIncPct);
        MAP_STAT(bannerAuraMagnitudeIncPct);
        MAP_STAT(immuneToCurses);
        MAP_STAT(tailwindOnStealth);
        MAP_STAT(aftershockAreaIncPct);
        MAP_STAT(heraldDamageIncPct);
        MAP_STAT(heraldAreaIncPct);
        MAP_STAT(heraldBaseCritPct);
        MAP_STAT(arcaneSurgeOnCritChancePct);
        MAP_STAT(arcaneSurgeEffectIncPct);
        MAP_STAT(onslaughtOnAxeKillChancePct);
        MAP_STAT(buffExpirySlowerPct);
        MAP_STAT(activeCharmDamageIncPct);
        MAP_STAT(chargeKeepChancePct);
        MAP_STAT(lifePerEnduranceConsumedPct);
        MAP_STAT(manaOnPowerConsumedPct);
        MAP_STAT(powerChargeSpellMorePct);
        MAP_STAT(enduranceOnRareHeavyStun);
        MAP_STAT(heraldIceColdDamageIncPct);
        MAP_STAT(heraldAshFireDamageIncPct);
        MAP_STAT(heraldThunderLightningDamageIncPct);
        MAP_STAT(arcaneSurgeRegeneratesLife);
        MAP_STAT(additionalCharmSlots);
        MAP_STAT(attackColdDamageIncPct);
        MAP_STAT(shieldDefencesIncPct);
        MAP_STAT(shieldAttackDamageIncPct);
        MAP_STAT(dualWieldAttackDamageIncPct);
        MAP_STAT(dualWieldAttackSpeedIncPct);
        MAP_STAT(meleeWeaponSpellDamageIncPct);
        MAP_STAT(martialWeaponSpellDamageIncPct);
        MAP_STAT(twoHandMeleeAreaIncPct);
        MAP_STAT(lowLifeAttackDamageIncPct);
        MAP_STAT(lowLifeLifeRegenIncPct);
        MAP_STAT(lowLifePercentLifeRegen);
        MAP_STAT(lowLifeArmourAndEvasionIncPct);
        MAP_STAT(lowLifeCastSpeedIncPct);
        MAP_STAT(fullLifeAttackDamageIncPct);
        MAP_STAT(fullLifeCastSpeedIncPct);
        MAP_STAT(fullLifeEvasionIncPct);
        MAP_STAT(fullLifeManaRegenIncPct);
        MAP_STAT(movingAttackDamageIncPct);
        MAP_STAT(movingEvasionIncPct);
        MAP_STAT(movingDeflectionIncPct);
        MAP_STAT(movingLifeRegenIncPct);
        MAP_STAT(movingManaRegenIncPct);
        MAP_STAT(stationaryArmourIncPct);
        MAP_STAT(stationaryLifeRegenIncPct);
        MAP_STAT(stationaryManaRegenIncPct);
        MAP_STAT(stationaryPercentLifeRegen);
        MAP_STAT(hitDamageIncAgainstElementalAilmentsPct);
        MAP_STAT(hitDamageIncAgainstAnyAilmentsPct);
        MAP_STAT(hitDamageIncAgainstIgnitedPct);
        MAP_STAT(hitDamageIncAgainstBurningPct);
        MAP_STAT(hitDamageIncAgainstFrozenPct);
        MAP_STAT_AS(moreEsRechargeRate, Multiply);
        MAP_STAT(esOnBlock);
        MAP_STAT(incDamageTakenPct);
        MAP_STAT(periodicGlory);
        MAP_STAT(crusadeDamage);
        MAP_STAT(crusadeProtection);
        MAP_STAT(armourBreakHitPct);
        MAP_STAT(armourBreakOnStunPct);
        MAP_STAT(armourBreakOnPinPct);
        MAP_STAT(armourBreakIncPct);
        MAP_STAT(armourBreakOnCritIncPct);
        MAP_STAT(armourBreakAgainstAilmentsIncPct);
        MAP_STAT(armourBreakDurationIncPct);
        MAP_STAT(fullyBrokenEffectIncPct);
        MAP_STAT(fullyBrokenFire);
        MAP_STAT(fullyBrokenColdLightning);
        MAP_STAT(fullyBrokenAllTypes);
        MAP_STAT(maimOnFullyBreakingArmour);
        MAP_STAT(ragePerMeleeHit);
        MAP_STAT(ragePerMeleeAxeHit);
        MAP_STAT(rageWhenHit);
        MAP_STAT(rageOnIgnite);
        MAP_STAT(rageFillChancePct);
        MAP_STAT(maximumRageBonus);
        MAP_STAT(maximumRageWithAxe);
        MAP_STAT(rageLossDelayBonus);
        MAP_STAT(rageLossDelayFasterPct);
        MAP_STAT(rageLossSlowerPct);
        MAP_STAT(maximumRageRegenPerSecondPct);
        MAP_STAT(noInherentRageLoss);
        MAP_STAT(manaRegenAppliesToRage);
        MAP_STAT(rageSpellDamageMorePct);
        MAP_STAT(attackLifeLeechPct);
        MAP_STAT(attackManaLeechPct);
        MAP_STAT(lifePerAttackHit);
        MAP_STAT(maxManaLeechRateIncPct);
        MAP_STAT(spellLifeLeechPct);
        MAP_STAT(thornsLifeLeechPct);
        MAP_STAT(lifeLeechRateIncPct);
        MAP_STAT(maxLifeLeechRateIncPct);
        MAP_STAT(lifeRecoupPct);
        MAP_STAT(manaRecoupPct);
        MAP_STAT(shieldRecoupPct);
        MAP_STAT(elementalLifeRecoupPct);
        MAP_STAT(elementalShieldRecoupPct);
        MAP_STAT(physicalLifeRecoupPct);
        MAP_STAT(deflectedLifeRecoupPct);
        MAP_STAT(preventedPhysicalLifeRecoupPct);
        MAP_STAT(recoupSpeedIncPct);
        MAP_STAT(spellImpaleChancePct);
        MAP_STAT(spellImpaleMagnitudeIncPct);
        MAP_STAT(hitDamageIncPct);
        MAP_STAT(presenceAreaIncPct);
        MAP_STAT(surroundedAreaIncPct);
        MAP_STAT(allyPresenceDamageIncPct);
        MAP_STAT(avoidLightStun);
        MAP_STAT(allyPresenceArmour);
        MAP_STAT(reducedIncomingCritBonusPct);
        MAP_STAT(reducedIncomingIgniteMagnitudePct);
        MAP_STAT(reducedIncomingShockMagnitudePct);
        MAP_STAT(deflectReductionCritBonusPct);
        MAP_STAT(deflectPreventsBleed);
        MAP_STAT(cooldownRecoveryIncPct);
        MAP_STAT(skillDurationIncPct);
        MAP_STAT(triggeredSpellDamageIncPct);
        MAP_STAT(channellingDamageIncPct);
        MAP_STAT(channellingSpeedIncPct);
        MAP_STAT(flatSpirit);
        MAP_STAT(incSpiritPct);
        MAP_STAT(incMovementSpeedPct);
        MAP_STAT(armourMovementPenaltyPct);
        MAP_STAT(ignoreArmourMovementPenalties);
        MAP_STAT(incSprintingMovementSpeedPct);
        MAP_STAT(incDualWieldMovementSpeedPct);
        MAP_STAT(incCharmMovementSpeedPct);
        MAP_STAT(incEsMovementSpeedPct);
        MAP_STAT(attackElementalPenetrationPct);
        MAP_STAT(manaAsLifeCostPct);
        MAP_STAT(spellManaAsLifeCostPct);
        MAP_STAT(incLifeCostPct);
        MAP_STAT(matchingBaseLifeCost);
        MAP_STAT(lifeCostSpellDamageIncPct);
        MAP_STAT(projectilePierceChancePct);
        MAP_STAT(additionalProjectileChancePct);
        MAP_STAT(additionalChainChancePct);
        MAP_STAT(additionalForkProjectileChancePct);
        MAP_STAT(additionalProjectiles);
        MAP_STAT(projectileSpeedIncPct);
        MAP_STAT(spellProjectileSpeedIncPct);
        MAP_STAT(projectileAilmentChanceIncPct);
        MAP_STAT(auraMagnitudeIncPct);
        MAP_STAT(heraldReservationEfficiencyPct);
        MAP_STAT(elementalSkillSpeedIncPct);
        MAP_STAT(lightningSkillSpeedIncPct);
        MAP_STAT(coldCastSpeedIncPct);
        MAP_STAT(lifeRecoveryOnKillPct);
        MAP_STAT(manaRecoveryOnKillPct);
        MAP_STAT(lifeOnKill);
        MAP_STAT(manaOnKill);
        MAP_STAT(armourAsDeflectionPct);
        MAP_STAT(noInherentManaRegen);
        MAP_STAT(noSpirit);
        MAP_STAT(bodyArmourIncPct);
        MAP_STAT(bodyEvasionIncPct);
        MAP_STAT(bodyEsIncPct);
        MAP_STAT(helmetEsIncPct);
        MAP_STAT(armourFromStrRequirementsPct);
        MAP_STAT_AS(baseBlockCapOverridePct, Override);
        MAP_STAT(blockedHitDamageTakenPct);
        MAP_STAT(energyShieldBypassPct);
        MAP_STAT_AS(maximumEvadePct, Minimum);
        MAP_STAT_AS(maximumPhysicalReductionPct, Minimum);
        MAP_STAT(addedAttackPhysicalMin);
        MAP_STAT(addedAttackPhysicalMax);
        MAP_STAT(addedAttackFireMin);
        MAP_STAT(addedAttackFireMax);
        MAP_STAT(addedAttackColdMin);
        MAP_STAT(addedAttackColdMax);
        MAP_STAT(addedAttackLightningMin);
        MAP_STAT(addedAttackLightningMax);
        MAP_STAT(stunBuildupIncPct);
        MAP_STAT(meleeStunBuildupIncPct);
        MAP_STAT(projectileStunBuildupIncPct);
        MAP_STAT(maceStunBuildupIncPct);
        MAP_STAT_AS(critStunBuildupMore, Multiply);
        MAP_STAT(witherPresenceSeconds);
        MAP_STAT(witherMagnitudeIncPct);
        MAP_STAT(witherEnemyDamageReductionPct);
        MAP_STAT(thornsBaseCritPct);
        MAP_STAT(thornsCritBonusIncPct);
        MAP_STAT(bodyGrantsThornsIncPct);
        MAP_STAT(maimAfterUnpinSeconds);
        MAP_STAT_AS(heavyStunMaceDamageMore, Multiply);
        MAP_STAT_AS(heavyStunDamageMore, Multiply);
        MAP_STAT(bodyArmourAsThornsPct);
        MAP_STAT(maxRunicWardIncPct);
        MAP_STAT(remnantRangeIncPct);
        MAP_STAT(maxFireInfusionBonus);
        MAP_STAT(maxColdInfusionBonus);
        MAP_STAT(maxLightningInfusionBonus);
        MAP_STAT(infusionDurationIncPct);
        MAP_STAT(infusionKeepChancePct);
        MAP_STAT(allSkillQuality);
        MAP_STAT(infusionDuplicateChancePct);
        MAP_STAT(differentInfusionOnCollect);
        MAP_STAT(powerChargeOnInfusionConsumed);
        MAP_STAT(elementalEquilibrium);
        MAP_STAT(remnantEffectIncPct);
        MAP_STAT(remnantExtraChancePct);
        MAP_STAT(remnantDoubleChancePct);
        MAP_STAT(purpleFlamesOnly);
        MAP_STAT(blueFlamesOnly);
        MAP_STAT(redFlamesOnly);
        MAP_STAT(thornsDamageIncPct);
        MAP_STAT_AS(esInsteadOfLifeStunThresholdPct, Override);
        MAP_STAT(stunThresholdIncPct);
        MAP_STAT(flatStunThreshold);
        MAP_STAT(esAsStunThresholdPct);
        MAP_STAT(itemArmourAsStunThresholdPct);
        MAP_STAT(heavyStunRareRecoveryPct);
        MAP_STAT(pinBuildupIncPct);
        MAP_STAT(pinDurationIncPct);
        MAP_STAT(shieldBlockDazeChancePct);
        MAP_STAT(incisionPhysicalTakenPct);
        MAP_STAT(dazeChancePct);
        MAP_STAT(dazeMagnitudeIncPct);
        MAP_STAT(dazeDurationIncPct);
        MAP_STAT(blindChancePct);
        MAP_STAT(attackBlindChancePct);
        MAP_STAT(blindEffectIncPct);
        MAP_STAT(blindDurationIncPct);
        MAP_STAT(shareBlindOnHit);
        MAP_STAT(attackMaimChancePct);
        MAP_STAT(spellHinderChancePct);
        MAP_STAT(hinderDurationIncPct);
        MAP_STAT(incisionChancePct);
        MAP_STAT(tenIncisionChancePct);
        MAP_STAT(incisionEffectIncPct);
        MAP_STAT(projectilePin);
        MAP_STAT(pinPhysicalSpellCrit);
        MAP_STAT(helmetStunThreshold);
        MAP_STAT(incFreezeBuildupPct);
        MAP_STAT(flammabilityIncPct);
        MAP_STAT(ailmentThresholdIncPct);
        MAP_STAT(elementalAilmentThresholdIncPct);
        MAP_STAT(esAsAilmentThresholdPct);
        MAP_STAT(freezeThresholdIncPct);
        MAP_STAT(esAsFreezeThresholdPct);
        MAP_STAT(incAilmentChancePct);
        MAP_STAT(incAilmentMagnitudePct);
        MAP_STAT(reducedIncomingAilmentDurationPct);
#undef MAP_STAT_AS
#undef MAP_STAT
    }

    void PassiveStatTotals::Merge(const PassiveStatTotals& source)
    {
        totems.Merge(source.totems);
        storm.Merge(source.storm);
        weaponNodes.Merge(source.weaponNodes);
        equipment.Merge(source.equipment);
        allies.Merge(source.allies);
        guardNodes.Merge(source.guardNodes);
        static const PassiveStatTotals defaults;
        if (source.conditional) {
            if (!conditional) {
                conditional = source.conditional;
            } else {
                auto combined = std::make_shared<ConditionalPassives>(*conditional);
                for (const auto& [condition, bonus] : source.conditional->groups) {
                    combined->groups[condition].Merge(bonus);
                }
                combined->needsTargetTraits |= source.conditional->needsTargetTraits;
                combined->hasTargetAilments |= source.conditional->hasTargetAilments;
                combined->hasTargetDamage |= source.conditional->hasTargetDamage;
                conditional = std::move(combined);
            }
        }
        VisitPassiveScalars([&](const char*, auto field, StatMerge merge) {
            auto& target = this->*field;
            const auto value = source.*field;
            if constexpr (std::is_same_v<decltype(value), const bool>) {
                target = target || value;
            } else if constexpr (std::is_integral_v<decltype(value)>) {
                target += value;
            } else {
                switch (merge) {
                case StatMerge::Add: target += value; break;
                case StatMerge::Multiply: target *= value; break;
                case StatMerge::Minimum: target = std::min(target, value); break;
                case StatMerge::Override:
                    if (value != defaults.*field) target = value;
                    break;
                case StatMerge::ClampedRatio: target = std::clamp(target + value, 0.0, 1.0); break;
                }
            }
        });

        for (std::size_t i = 0; i < armourAppliesPct.size(); ++i) {
            armourAppliesPct[i] += source.armourAppliesPct[i];
            penetrationPct[i] += source.penetrationPct[i];
            extraDamage.attackGain[i] += source.extraDamage.attackGain[i];
            extraDamage.spellGain[i] += source.extraDamage.spellGain[i];
            for (std::size_t j = 0; j < extraDamage.gain[i].size(); ++j) {
                extraDamage.gain[i][j] += source.extraDamage.gain[i][j];
            }
        }
        extraDamage.randomElementGainPct += source.extraDamage.randomElementGainPct;
        extraDamage.coldAsFireAgainstFrozenPct += source.extraDamage.coldAsFireAgainstFrozenPct;
        extraDamage.physicalAsFireAgainstHeavyStunnedPct += source.extraDamage.physicalAsFireAgainstHeavyStunnedPct;
        extraDamage.physicalAsColdAgainstDazedPct += source.extraDamage.physicalAsColdAgainstDazedPct;
        extraDamage.physicalAsLightningAgainstDazedPct += source.extraDamage.physicalAsLightningAgainstDazedPct;
        extraDamage.physicalAsColdAgainstShockedPct += source.extraDamage.physicalAsColdAgainstShockedPct;
        extraDamage.physicalAsLightningAgainstChilledPct += source.extraDamage.physicalAsLightningAgainstChilledPct;
        for (std::size_t i = 0; i < additionalSpellProjectilesChancePct.size(); ++i) {
            additionalSpellProjectilesChancePct[i] += source.additionalSpellProjectilesChancePct[i];
        }
        for (std::size_t i = 0; i < ailments.size(); ++i) {
            ailments[i].chanceIncPct += source.ailments[i].chanceIncPct;
            ailments[i].magnitudeIncPct += source.ailments[i].magnitudeIncPct;
            ailments[i].durationIncPct += source.ailments[i].durationIncPct;
            ailments[i].damageFasterPct += source.ailments[i].damageFasterPct;
        }
        for (std::size_t i = 0; i < weapons.size(); ++i) {
            weapons[i].damageIncPct += source.weapons[i].damageIncPct;
            weapons[i].speedIncPct += source.weapons[i].speedIncPct;
            weapons[i].critChanceIncPct += source.weapons[i].critChanceIncPct;
            weapons[i].critBonusIncPct += source.weapons[i].critBonusIncPct;
            weapons[i].physicalDamageIncPct += source.weapons[i].physicalDamageIncPct;
        }
        for (std::size_t i = 0; i < chargeGain.size(); ++i) {
            if (source.chargeGain[i] != defaults.chargeGain[i]) {
                chargeGain[i] = source.chargeGain[i];
            }
            charges[i].durationIncPct += source.charges[i].durationIncPct;
            charges[i].additionalChancePct += source.charges[i].additionalChancePct;
            charges[i].fillChancePct += source.charges[i].fillChancePct;
        }
        poe2 = poe2 || source.poe2;
        choiceRules = choiceRules || source.choiceRules;
        for (std::size_t i = 0; i < requiredAttributeSkillLevels.size(); ++i)
            requiredAttributeSkillLevels[i] += source.requiredAttributeSkillLevels[i];
        parsedStatLines += source.parsedStatLines;
        unparsedStatLines += source.unparsedStatLines;
    }

    std::map<std::string, double> PassiveStatParser::Describe(const PassiveStatTotals& totals)
    {
        const PassiveStatTotals defaults;
        std::map<std::string, double> result;
        totals.totems.Describe(result);
        totals.storm.Describe(result);
        totals.weaponNodes.Describe(result);
        totals.equipment.Describe(result);
        totals.allies.Describe(result);
        totals.guardNodes.Describe(result);
        constexpr std::string_view attributes[]{ "strength", "dexterity", "intelligence" };
        for (std::size_t i = 0; i < totals.requiredAttributeSkillLevels.size(); ++i) {
            if (const auto bonus = totals.requiredAttributeSkillLevels[i]; bonus != 0)
                result.emplace(std::format("requiredAttributeSkillLevels.{}", attributes[i]), bonus);
        }
        VisitPassiveScalars([&](const char* name, auto field, StatMerge) {
            if (totals.*field != defaults.*field) result.emplace(name, totals.*field);
        });
        constexpr std::string_view types[]{ "physical", "fire", "cold", "lightning", "chaos" };
        for (std::size_t i = 0; i < totals.armourAppliesPct.size(); ++i) {
            if (totals.armourAppliesPct[i] != 0.0) result.emplace(std::string("armourAppliesPct.") + types[i].data(), totals.armourAppliesPct[i]);
            if (totals.penetrationPct[i] != 0.0) result.emplace(std::string("penetrationPct.") + types[i].data(), totals.penetrationPct[i]);
            if (totals.extraDamage.attackGain[i] != 0.0) result.emplace(std::string("attackGainPct.") + types[i].data(), totals.extraDamage.attackGain[i]);
            if (totals.extraDamage.spellGain[i] != 0.0) result.emplace(std::string("spellGainPct.") + types[i].data(), totals.extraDamage.spellGain[i]);
            for (std::size_t j = 0; j < totals.extraDamage.gain[i].size(); ++j) {
                const double gain = totals.extraDamage.gain[i][j];
                if (gain != 0.0) result.emplace(std::string("gainPct.") + types[i].data() + "." + types[j].data(), gain);
            }
        }
        for (std::size_t i = 1; i < totals.additionalSpellProjectilesChancePct.size(); ++i) {
            const auto chance = totals.additionalSpellProjectilesChancePct[i];
            if (chance != 0.0) result.emplace("additionalSpellProjectilesChancePct." + std::to_string(i), chance);
        }
        if (totals.extraDamage.randomElementGainPct != 0.0)
            result.emplace("randomElementGainPct", totals.extraDamage.randomElementGainPct);
        if (totals.extraDamage.coldAsFireAgainstFrozenPct != 0.0)
            result.emplace("coldAsFireAgainstFrozenPct", totals.extraDamage.coldAsFireAgainstFrozenPct);
        if (totals.extraDamage.physicalAsFireAgainstHeavyStunnedPct != 0.0) result.emplace("physicalAsFireAgainstHeavyStunnedPct", totals.extraDamage.physicalAsFireAgainstHeavyStunnedPct);
        if (totals.extraDamage.physicalAsColdAgainstDazedPct != 0.0) result.emplace("physicalAsColdAgainstDazedPct", totals.extraDamage.physicalAsColdAgainstDazedPct);
        if (totals.extraDamage.physicalAsLightningAgainstDazedPct != 0.0) result.emplace("physicalAsLightningAgainstDazedPct", totals.extraDamage.physicalAsLightningAgainstDazedPct);
        if (totals.extraDamage.physicalAsColdAgainstShockedPct != 0.0)
            result.emplace("physicalAsColdAgainstShockedPct", totals.extraDamage.physicalAsColdAgainstShockedPct);
        if (totals.extraDamage.physicalAsLightningAgainstChilledPct != 0.0)
            result.emplace("physicalAsLightningAgainstChilledPct", totals.extraDamage.physicalAsLightningAgainstChilledPct);
        constexpr std::string_view ailments[]{ "ignite", "chill", "freeze", "shock", "bleed", "poison" };
        for (std::size_t i = 0; i < totals.ailments.size(); ++i) {
            const auto& stats = totals.ailments[i];
            const std::string prefix = std::string(ailments[i]) + ".";
            if (stats.chanceIncPct != 0.0) result.emplace(prefix + "chanceIncPct", stats.chanceIncPct);
            if (stats.magnitudeIncPct != 0.0) result.emplace(prefix + "magnitudeIncPct", stats.magnitudeIncPct);
            if (stats.durationIncPct != 0.0) result.emplace(prefix + "durationIncPct", stats.durationIncPct);
            if (stats.damageFasterPct != 0.0) result.emplace(prefix + "damageFasterPct", stats.damageFasterPct);
        }
        constexpr std::string_view charges[]{ "endurance", "frenzy", "power" };
        for (std::size_t i = 0; i < totals.chargeGain.size(); ++i) {
            if (totals.chargeGain[i] != defaults.chargeGain[i]) {
                result.emplace(std::string("chargeGain.") + charges[i].data(), static_cast<double>(totals.chargeGain[i]));
            }
            const auto& stats = totals.charges[i];
            const std::string prefix = std::string(charges[i]) + "Charge.";
            if (stats.durationIncPct != 0.0) result.emplace(prefix + "durationIncPct", stats.durationIncPct);
            if (stats.additionalChancePct != 0.0) result.emplace(prefix + "additionalChancePct", stats.additionalChancePct);
            if (stats.fillChancePct != 0.0) result.emplace(prefix + "fillChancePct", stats.fillChancePct);
        }
        constexpr std::string_view weapons[]{ "oneHand", "twoHand", "sword", "axe", "mace", "dagger", "bow", "crossbow" };
        for (std::size_t i = 0; i < totals.weapons.size(); ++i) {
            const auto& stats = totals.weapons[i];
            const std::string prefix = std::string(weapons[i]) + ".";
            if (stats.physicalDamageIncPct != 0.0) result.emplace(prefix + "physicalDamageIncPct", stats.physicalDamageIncPct);
            if (stats.damageIncPct != 0.0) result.emplace(prefix + "damageIncPct", stats.damageIncPct);
            if (stats.speedIncPct != 0.0) result.emplace(prefix + "speedIncPct", stats.speedIncPct);
            if (stats.critChanceIncPct != 0.0) result.emplace(prefix + "critChanceIncPct", stats.critChanceIncPct);
            if (stats.critBonusIncPct != 0.0) result.emplace(prefix + "critBonusIncPct", stats.critBonusIncPct);
        }
        if (totals.conditional) {
            for (const auto& [condition, bonus] : totals.conditional->groups) {
                const auto suffix = std::ranges::find(kConditionalSuffixes, condition, &ConditionalSuffix::predicate);
                std::string name;
                if (condition.kind == PC::RecentPinnedEnemies) name = "per enemy pinned in the past 8 seconds, up to 50%";
                else if (condition.kind == PC::DifferentNonInstantSpells) name = "per different non-instant spell in the past 8 seconds";
                else if (condition.kind == PC::RecentIgnitedEnemies) name = "per enemy ignited in the past 8 seconds, up to 40%";
                else if (condition.kind == PC::RecentFrozenEnemies) name = "per enemy frozen in the past 8 seconds, up to 40%";
                else if (condition.kind == PC::RecentKills) name = std::format("per kill recently, up to {} stacks", condition.threshold);
                else if (suffix != std::end(kConditionalSuffixes)) {
                    name = Trim(suffix->suffix);
                } else {
                    switch (condition.kind) {
                    case PC::Crit: name = std::format("critical hit in past {} seconds", condition.threshold); break;
                    case PC::Stunned: name = std::format("stunned in past {} seconds", condition.threshold); break;
                    case PC::RechargeStart: name = std::format("recharge started in past {} seconds", condition.threshold); break;
                    case PC::PerMaxLife: name = std::format("per {} maximum life", condition.threshold); break;
                    case PC::PerCurrentLife: name = std::format("per {} current life", condition.threshold); break;
                    case PC::PerMaxMana: name = std::format("per {} maximum mana", condition.threshold); break;
                    case PC::TargetUnique: name = "against unique enemies"; break;
                    case PC::TargetIgnited: name = "against ignited enemies"; break;
                    case PC::TargetFrozen: name = "against frozen enemies"; break;
                    case PC::TargetDistance: name = std::format("{} {} metres",
                        condition.distance == DistanceFilter::Within ? "within" : "further than", condition.threshold); break;
                    case PC::RecentIncomingHits: name = std::format("per recent hit, up to {} stacks", condition.threshold); break;
                    case PC::PerStrength: name = std::format("per {} strength", condition.threshold); break;
                    case PC::PerDexterity: name = std::format("per {} dexterity", condition.threshold); break;
                    case PC::PerIntelligence: name = std::format("per {} intelligence", condition.threshold); break;
                    case PC::PerLowestAttribute: name = std::format("per {} of lowest attribute", condition.threshold); break;
                    case PC::PerRage: name = std::format("per {} rage", condition.threshold); break;
                    default: break;
                    }
                }
                for (const auto& [field, value] : Describe(bonus))
                    result.emplace(name + "." + field, value);
            }
        }
        return result;
    }

    bool PassiveStatParser::ValidChoiceBundle(std::uint32_t node, std::span<const std::string> lines, bool keystone)
    {
        if (node == 33369) return false;  // Vaal Pact stays off even if the general leech parser grows.
        if (node && !InFirstPassiveBatch(node)) return true;
        if (!ValidTotemNode(lines, keystone) || !ValidStormNode(lines, keystone, node)) return false;
        // The whole exchange is the node. Leaving a supported line after a data update
        // must never turn a missing cost into a free bonus (or the reverse).
        const auto matches = [&](std::initializer_list<std::string_view> expected) {
            if (keystone || lines.size() != expected.size()) return false;
            PassiveStatTotals probe;
            probe.choiceRules = true;
            for (const auto key : expected) {
                if (!std::ranges::any_of(lines, [&](const auto& line) { return ToLowerAscii(Trim(line)) == key; }) ||
                    !ParsePoe2Line(key, probe, false, node)) return false;
            }
            return true;
        };
        switch (node) {
        case 8143: return matches({
            "+1 to spirit for every 8 item energy shield on equipped body armour",
            "+1 to spirit for every 20 evasion rating on equipped body armour",
            "cannot gain spirit from equipment" });
        case 12964: return matches({
            "aura skills have 14% increased magnitudes",
            "your aura buffs do not affect allies" });
        case 30904: return matches({
            "hit damage is taken from mana before life if your current mana is higher than your current life",
            "15% less maximum life",
            "15% less maximum mana" });
        case 32637: return matches({
            "defend with 200% of armour",
            "enemies have an accuracy penalty against you based on distance",
            "maximum chance to evade is 50%",
            "maximum physical damage reduction is 50%" });
        case 33570: return matches({
            "10% of damage taken bypasses energy shield",
            "no inherent mana regeneration",
            "regenerate mana equal to 6% of maximum life per second" });
        case 37078: return matches({
            "10% chance for enemies you kill to explode, dealing 100% of their maximum life as physical damage",
            "chance is doubled against undead and demons" });
        case 63254: return matches({
            "evasion rating from equipped helmet, gloves and boots is doubled",
            "evasion rating from equipped body armour is halved" });
        case 63830: return matches({
            "enemies you mark have 10% reduced accuracy rating",
            "enemies you mark take 10% increased damage" });
        case 65173: return matches({
            "physical damage reduction from armour is based on your combined armour and evasion rating",
            "25% less evasion rating" });
        default: return true;
        }
    }

    bool PassiveStatParser::SupportsPoe2Keystone(std::span<const std::string> lines, bool choiceRules, std::uint32_t node)
    {
        if (choiceRules && !ValidChoiceBundle(node, lines, true)) return false;
        PassiveStatTotals probe;
        probe.choiceRules = choiceRules;
        for (const auto& line : lines)
            if (!ParsePoe2Line(line, probe, true, node)) return false;
        // Never combine an orphaned benefit on one keystone with a drawback from another.
        return probe.painAttunementOnHit == probe.painAttunementCritPenalty &&
            probe.witheredAffectsChaosHits == probe.cannotDealDamageOverTime;
    }

    PassiveStatTotals PassiveStatParser::AggregateTree(
        const PassiveTreeData& data,
        const PassiveTreeState& state)
    {
        PassiveStatTotals totals;
        if (!data.IsLoaded() || !state.classSelected) {
            return totals;
        }

        totals.poe2 = data.Generation() == 1;
        totals.choiceRules = data.UsesChoiceRules();
        const auto withheld = [&](std::span<const std::string> lines, bool keystone, std::uint32_t id) {
            if (!UnimplementedPoe2ManaRegenReplacement(lines, totals.choiceRules, id).empty()) return true;
            if (keystone) return !SupportsPoe2Keystone(lines, totals.choiceRules, id);
            if (LeavesOnlyPoe2Drawbacks(lines, totals.choiceRules, id)) return true;
            return std::ranges::any_of(lines, [&](const auto& line) {
                if (!IsPoe2Drawback(line)) return false;
                PassiveStatTotals probe;
                probe.choiceRules = totals.choiceRules;
                return !ParsePoe2Line(line, probe, false, id);
            });
        };
        auto processStats = [&](std::span<const std::string> lines, bool keystone = false, std::uint32_t id = 0) {
            if (totals.poe2 && ((totals.choiceRules && !ValidChoiceBundle(id, lines, keystone)) || withheld(lines, keystone, id))) {
                totals.unparsedStatLines += lines.size();
                return;
            }
            for (const auto& line : lines) {
                if (totals.poe2 ? ParsePoe2Line(line, totals, keystone, id) : ParseLine(line, totals)) {
                    ++totals.parsedStatLines;
                } else {
                    ++totals.unparsedStatLines;
                }
            }
        };

        for (const auto nid : state.allocatedNodes) {
            const auto* node = data.FindNode(nid);
            if (!node) continue;
            if (totals.poe2) {
                if (totals.choiceRules) {
                    if (!node->choiceEffects.empty()) {
                        const auto* effect = PassiveTree::SelectedEffect(*node, state);
                        if (!effect || effect->deferred) continue;
                    } else if (node->deferred) {
                        continue;
                    }
                }
                processStats(PassiveTree::ResolveNode(*node, state).stats, node->kind == PassiveNodeKind::Keystone, nid);
            } else {
                processStats(node->stats);
            }
        }

        for (const auto& [mNodeId, effId] : state.masterySelections) {
            (void)mNodeId;
            const auto* eff = data.FindMasteryEffect(effId);
            if (!eff) continue;
            processStats(eff->stats);
        }

        return totals;
    }
}
