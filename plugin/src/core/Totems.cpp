#include "core/Totems.h"
#include "core/PassiveStatParser.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>

namespace SkyrimPoE::Core
{
    namespace
    {
        using P = TotemPassives;
        using B = TotemOwnerBonuses;
        using K = TotemKind;
        constexpr auto kRecent = 4.0;
        constexpr auto kStartingMana = 30.0;
        constexpr unsigned kSpiritPerTotem = 75;

        // One grammar for parsing, additive merging and diagnostics. Only integer amounts from the
        // 1.0 tree occur here. A full suffix match prevents a generic damage line from swallowing a condition.
        struct Number
        {
            std::string_view pattern;
            const char* name;
            double P::* stat{};
            double B::* owner{};
        };
#define TOTEM(pattern, field) Number{ pattern, #field, &P::field, nullptr }
#define OWNER(pattern, field) Number{ pattern, "owner." #field, nullptr, &B::field }
        constexpr Number kNumbers[]{
            TOTEM("#% increased totem damage", damagePct),
            TOTEM("#% increased totem life", lifePct),
            TOTEM("#% increased totem duration", durationPct),
            TOTEM("#% increased totem placement speed", placementSpeedPct),
            TOTEM("#% increased totem placement range", placementRangePct),
            TOTEM("#% increased area of effect for skills used by totems", areaPct),
            TOTEM("spells cast by totems have #% increased cast speed", castSpeedPct),
            TOTEM("attacks used by totems have #% increased attack speed", attackSpeedPct),
            TOTEM("skills used by totems have #% more skill speed", skillSpeedMorePct),
            TOTEM("#% increased mana cost efficiency of skills used by totems", manaEfficiencyPct),
            TOTEM("#% increased cost efficiency of skills used by totems", costEfficiencyPct),
            TOTEM("#% increased ballista damage", ballistaDamagePct),
            TOTEM("#% increased ballista critical damage bonus", ballistaCritBonusPct),
            TOTEM("attacks used by ballistas have #% increased attack speed", ballistaSpeedPct),
            TOTEM("#% increased ballista immobilisation buildup", ballistaImmobilisationPct),
            TOTEM("totems have #% additional physical damage reduction", physicalReductionPct),
            TOTEM("totems gain +#% to all elemental resistances", elementalResist),
            TOTEM("totems gain +#% to all maximum elemental resistances", maxElementalResist),
            TOTEM("totems regenerate #% of maximum life per second", regenPct),
            TOTEM("#% of damage from hits is taken from your nearest totem's life before you", redirectPct),
            TOTEM("totems die # seconds after their life is reduced to 0", deathDelay),
            TOTEM("gain # rage when you summon a totem", rageOnPlace),
            TOTEM("every rage also grants #% increased totem damage", damagePerRagePct),
            TOTEM("every rage also grants #% increased totem stun buildup", stunPerRagePct),
            TOTEM("enemies killed by your melee totems have a #% chance to explode, dealing 25% of their maximum life as fire damage", meleeExplosionChancePct),
            TOTEM("#% increased attack and cast speed if you've summoned a totem recently", recentSpeedPct),
            TOTEM("#% increased armour and evasion rating per summoned totem in your presence", nearbyArmourEvasionPct),
            TOTEM("#% increased attack damage per summoned totem in your presence", nearbyAttackDamagePct),
            TOTEM("+# to maximum number of summoned totems", extraLimit),
            TOTEM("+# to maximum number of summoned totems which use melee attacks", extraMelee),
            TOTEM("+# to ballista totem limit", extraBallista),
            OWNER("+#% to chaos resistance while you have a totem", chaosResist),
            OWNER("+#% to cold resistance while you have a totem", coldResist),
            OWNER("+#% to fire resistance while you have a totem", fireResist),
            OWNER("+#% to lightning resistance while you have a totem", lightningResist),
            OWNER("+#% to maximum elemental resistances while you have a totem", maxElementalResist),
            OWNER("regenerate #% of maximum life per second while you have a totem", lifeRegenPct),
            OWNER("#% increased attack speed while you have a totem", attackSpeedPct),
            OWNER("#% increased area of effect while you have a totem", areaPct),
            OWNER("gain #% of damage as extra fire damage while you have a totem", fireGainPct),
            OWNER("gain #% of damage as extra lightning damage while you have a totem", lightningGainPct),
            OWNER("gain #% of damage as extra cold damage while you have a totem", coldGainPct),
            OWNER("#% reduced duration of ignites inflicted on you while you have a totem", igniteDurationRedPct),
            OWNER("#% reduced duration of shock inflicted on you while you have a totem", shockDurationRedPct),
            OWNER("#% reduced duration of chill inflicted on you while you have a totem", chillDurationRedPct),
            OWNER("#% more armour from equipped boots while you have a totem", bootsArmourMorePct),
            OWNER("hits against you have #% reduced critical damage bonus while you have a totem", incomingCritBonusRedPct),
            OWNER("#% of armour also applies to elemental damage while you have a totem", elementalArmourPct)
        };
#undef OWNER
#undef TOTEM
        struct Flag { std::string_view line; const char* name; bool P::* field; bool keystone; };
        constexpr Flag kFlags[]{
            { "totems you place grant embankment auras", "embankments", &P::embankments, false },
            { "your totems cannot die if they have been summoned recently", "preventRecentDeath", &P::preventRecentDeath, false },
            { "totems only use skills when you fire an attack projectile", "manual", &P::manual, false },
            { "your totem limit is doubled", "doubled", &P::doubled, true },
            { "no charge requirement for placing totems", "freePlacement", &P::freePlacement, true },
            { "totems reserve 75 spirit each", "reserve", &P::reserve, true }
        };

        std::string Normalize(std::string_view line)
        {
            constexpr auto spaces = " \t\r\n";
            const auto begin = line.find_first_not_of(spaces);
            if (begin == line.npos) return {};
            std::string result(line.substr(begin, line.find_last_not_of(spaces) - begin + 1));
            for (auto& c : result)
                if ('A' <= c && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
            return result;
        }

        bool Parse(std::string_view line, P& p, bool keystone)
        {
            for (const auto& f : kFlags) {
                if (keystone == f.keystone && line == f.line) {
                    p.*f.field = true;
                    return true;
                }
            }
            if (keystone) return false;
            for (const auto& rule : kNumbers) {
                const auto mark = rule.pattern.find('#');
                const auto suffix = rule.pattern.substr(mark + 1);
                if (line.size() <= mark + suffix.size() || !line.starts_with(rule.pattern.substr(0, mark)) ||
                    !line.ends_with(suffix)) continue;
                const auto number = line.substr(mark, line.size() - mark - suffix.size());
                unsigned value{};
                const auto [end, ec] = std::from_chars(number.data(), number.data() + number.size(), value);
                if (ec != std::errc{} || end != number.data() + number.size() || value == 0 || value > 100) continue;
                if (rule.owner) p.whilePresent.*rule.owner += value;
                else p.*rule.stat += value;
                if (rule.stat == &P::meleeExplosionChancePct) p.meleeExplosionLifePct = 25;
                return true;
            }
            return false;
        }

        bool Finite(TotemPosition a) noexcept
        {
            return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
        }

        double DistanceSquared(TotemPosition a, TotemPosition b) noexcept
        {
            const double x = static_cast<double>(a.x) - b.x;
            const double y = static_cast<double>(a.y) - b.y;
            const double z = static_cast<double>(a.z) - b.z;
            return x * x + y * y + z * z;
        }

        double Factor(double pct) noexcept { return std::max(0.0, 1.0 + pct / 100.0); }

        // Pools of restricted slots are not fungible. Fill them first; only excess uses the shared limit.
        struct Slots
        {
            int ballista{}, melee{}, other{};
            void Add(K kind)
            {
                if (IsBallista(kind)) ++ballista;
                else if (IsMeleeTotem(kind)) ++melee;
                else ++other;
            }
            int Excess(const P& p) const
            {
                const auto shared = p.Limit(K::Spell);
                return other + std::max(0, ballista - (p.Limit(K::Siege) - shared)) +
                    std::max(0, melee - (p.Limit(K::Warrior) - shared)) - shared;
            }
        };

        template <typename Slot>
        std::uint64_t OldestExcess(std::span<const Slot> active, const P& p, K add = K::Count)
        {
            Slots slots;
            for (const auto& t : active) slots.Add(t.kind);
            if (add != K::Count) slots.Add(add);
            if (slots.Excess(p) <= 0) return 0;
            for (const auto& t : active) {
                // Never evict a dedicated ballista/warrior if doing so cannot free the requested slot.
                if (IsBallista(t.kind) && slots.ballista <= p.Limit(K::Siege) - p.Limit(K::Spell)) continue;
                if (IsMeleeTotem(t.kind) && slots.melee <= p.Limit(K::Warrior) - p.Limit(K::Spell)) continue;
                return t.id;
            }
            return 0;
        }
    }

    bool ParseTotemPassive(std::string_view line, PassiveStatTotals& out, bool keystone)
    {
        if (!out.choiceRules) return false;
        // ParsePoe2Line already normalizes; do not allocate or scan 48 rules for unrelated lines.
        if (line.find("totem") == line.npos && line.find("ballista") == line.npos) {
            if (line.find_first_of("TB") == line.npos || !Parse(Normalize(line), out.totems, keystone)) return false;
        } else if (!Parse(line, out.totems, keystone)) return false;
        out.totems.enabled = true;
        return true;
    }

    bool ValidTotemNode(std::span<const std::string> lines, bool keystone)
    {
        P parsed{};
        std::size_t matches{};
        for (const auto& line : lines) {
            const auto text = Normalize(line);
            if (text.find("totem") == text.npos && text.find("ballista") == text.npos) continue;
            if (!Parse(text, parsed, keystone)) return false;
            ++matches;
        }
        if (!matches) return true;
        if (keystone) return lines.size() == 3 && parsed.Bond();
        // Both +1 paths are complete three-line nodes. Never let #39411 (spirits) supply a stray +1,
        // or pair a speed modifier from one incomplete node with the manual trigger on a different node.
        if (parsed.extraLimit || parsed.manual || parsed.skillSpeedMorePct || parsed.deathDelay || parsed.costEfficiencyPct)
            return lines.size() == 3 && parsed.extraLimit == 1 &&
                ((parsed.manual && parsed.skillSpeedMorePct == 30) ||
                 (parsed.deathDelay == 6 && parsed.costEfficiencyPct == 50));
        return true;
    }

    void TotemPassives::Merge(const P& source)
    {
        enabled |= source.enabled;
        for (const auto& rule : kNumbers) {
            if (rule.owner) whilePresent.*rule.owner += source.whilePresent.*rule.owner;
            else this->*rule.stat += source.*rule.stat;
        }
        meleeExplosionLifePct = std::max(meleeExplosionLifePct, source.meleeExplosionLifePct);
        for (const auto& f : kFlags) this->*f.field |= source.*f.field;
    }

    void TotemPassives::Describe(std::map<std::string, double>& result) const
    {
        for (const auto& rule : kNumbers) {
            const auto amount = rule.owner ? whilePresent.*rule.owner : this->*rule.stat;
            if (amount != 0) result.emplace(std::string("totems.") + rule.name, amount);
        }
        if (meleeExplosionLifePct != 0) result.emplace("totems.meleeExplosionLifePct", meleeExplosionLifePct);
        for (const auto& f : kFlags)
            if (this->*f.field) result.emplace(std::string("totems.") + f.name, 1.0);
    }

    void TotemOwnerBonuses::Apply(PassiveStatTotals& p) const
    {
        p.incAttackSpeedPct += attackSpeedPct;
        p.incCastSpeedPct += castSpeedPct;
        p.incAttackDamagePct += attackDamagePct;
        p.incArmourAndEvasionPct += armourEvasionPct;
        p.incAreaOfEffectPct += areaPct;
        p.percentLifeRegen += lifeRegenPct;
        p.equipment.sharedMaxFireResist += maxElementalResist;
        p.maxFireResistBonus += maxElementalResist;
        p.maxColdResistBonus += maxElementalResist;
        p.maxLightningResistBonus += maxElementalResist;
        p.fireResist += fireResist;
        p.coldResist += coldResist;
        p.lightningResist += lightningResist;
        p.chaosResist += chaosResist;
        p.incomingIgniteDurationRedPct += igniteDurationRedPct;
        p.incomingShockDurationRedPct += shockDurationRedPct;
        p.storm.incomingChillDurationRedPct += chillDurationRedPct;
        p.reducedIncomingCritBonusPct += incomingCritBonusRedPct;
        p.incGlobalCritChancePct += critChanceIncPct;
        for (auto& gain : p.extraDamage.gain) {
            gain[static_cast<std::size_t>(DamageType::Fire)] += fireGainPct;
            gain[static_cast<std::size_t>(DamageType::Cold)] += coldGainPct;
            gain[static_cast<std::size_t>(DamageType::Lightning)] += lightningGainPct;
        }
        for (const auto type : { DamageType::Fire, DamageType::Cold, DamageType::Lightning })
            p.armourAppliesPct[static_cast<std::size_t>(type)] += elementalArmourPct;
    }

    // 1.0.1 ActiveSkills: Mortar Cannon has TotemsAreBallistae. Both Shockwave and Warrior are Melee.
    bool IsBallista(K k) noexcept { return k == K::Artillery || k == K::Siege || k == K::Mortar; }
    bool IsMeleeTotem(K k) noexcept { return k == K::Shockwave || k == K::Warrior; }
    bool IsSpellTotem(K k) noexcept { return k == K::Spell || k == K::Effigy; }

    int TotemPassives::Limit(K kind) const noexcept
    {
        if (!enabled || kind >= K::Count) return 0;
        const double bonus = IsBallista(kind) ? extraBallista : IsMeleeTotem(kind) ? extraMelee : 0.0;
        const double amount = (1 + extraLimit + bonus) * (Bond() ? 2 : 1);
        return std::isfinite(amount) ? static_cast<int>(std::clamp(amount, 0.0, static_cast<double>(kMaxTotems))) : 0;
    }

    double TotemPassives::PlacementTime() const noexcept { return 0.6 / Factor(placementSpeedPct); }
    double TotemPassives::PlacementRange() const noexcept { return 8.0 * Factor(placementRangePct); }
    double TotemPassives::Duration() const noexcept { return 8.0 * Factor(durationPct); }
    double TotemPassives::Interval(K kind) const noexcept
    {
        const double speed = IsSpellTotem(kind) ? castSpeedPct : attackSpeedPct + (IsBallista(kind) ? ballistaSpeedPct : 0.0);
        return 1.0 / (Factor(speed) * Factor(manual ? skillSpeedMorePct : 0.0));
    }
    double TotemPassives::SkillCost(double base) const noexcept
    {
        return std::max(0.0, base) / Factor(manaEfficiencyPct + costEfficiencyPct);
    }

    const TotemEntry* TotemState::Find(std::uint64_t id) const noexcept
    {
        for (const auto& t : Active())
            if (t.id == id) return &t;
        return nullptr;
    }

    unsigned TotemState::ReservedSpirit() const noexcept
    {
        unsigned result{};
        for (const auto& t : Active()) result += t.spirit;
        return result;
    }

    void TotemState::Reset() noexcept
    {
        data_ = {};
        pending_ = {};
        request_ = {};
        lastShots_ = {};
        latestShot_ = 0;
        // Do not reset sequence_: delayed messages to a previous world must never find a live id.
    }

    bool TotemState::Remove(std::uint64_t id) noexcept
    {
        const auto* item = Find(id);
        if (!item) return false;
        const auto index = static_cast<std::size_t>(item - data_.entries.data());
        --data_.count;
        for (auto i = index; i < data_.count; ++i) {
            data_.entries[i] = data_.entries[i + 1];
            lastShots_[i] = lastShots_[i + 1];
        }
        data_.entries[data_.count] = {};
        lastShots_[data_.count] = 0;
        return true;
    }

    std::optional<TotemPlan> TotemState::Plan(const P& p, const TotemPlacement& req, TotemRefusal* why) const
    {
        const auto refuse = [why](TotemRefusal reason) {
            if (why) *why = reason;
            return std::nullopt;
        };
        if (why) *why = TotemRefusal::Other;
        if (!p.enabled || req.kind >= K::Count || !req.owner || !req.validGround || !Finite(req.position) ||
            (req.kind == K::Spell && !req.source) || (data_.count && data_.entries[0].owner != req.owner) ||
            !std::isfinite(req.distanceMetres) || req.distanceMetres < 0 || req.distanceMetres > p.PlacementRange() ||
            !std::isfinite(req.ownerMaxLife) || req.ownerMaxLife <= 0 || !std::isfinite(req.mana) ||
            !std::isfinite(req.freeSpirit) || req.freeSpirit < 0 || !p.Limit(req.kind)) return std::nullopt;

        TotemPlan plan{};
        plan.seconds = p.PlacementTime();
        if (!std::isfinite(plan.seconds) || plan.seconds <= 0) return std::nullopt;
        plan.replaceId = OldestExcess(Active(), p, req.kind);
        if (!plan.replaceId && data_.count == kMaxTotems) return std::nullopt;
        // If a passive was removed during a queued cast, require Reconcile before installing.
        Slots after;
        for (const auto& t : Active()) {
            if (t.spirit != (p.Bond() ? kSpiritPerTotem : 0)) return std::nullopt;
            if (t.id != plan.replaceId) after.Add(t.kind);
        }
        after.Add(req.kind);
        if (after.Excess(p) > 0) return std::nullopt;
        if (p.Bond()) {
            plan.spirit = kSpiritPerTotem;
            const auto* refund = Find(plan.replaceId);
            if (req.freeSpirit + (refund ? refund->spirit : 0) < plan.spirit) return refuse(TotemRefusal::Spirit);
        } else {
            plan.mana = 10;
            // 1.0.1 ActiveSkills: ancestral_warrior_totem and summon_meta_totem_spell.
            if (req.kind == K::Warrior) plan.endurance = 3;
            if (req.kind == K::Spell) {
                plan.power = std::min(3u, req.power);
                plan.endurance = 3 - plan.power;
            }
            if (req.mana < plan.mana) return refuse(TotemRefusal::Mana);
            if (req.endurance < plan.endurance) return refuse(TotemRefusal::Charges);
        }
        if (why) *why = TotemRefusal::None;
        return plan;
    }

    std::optional<TotemPlan> TotemState::Prepare(const P& p, const TotemPlacement& req, TotemRefusal* why)
    {
        pending_ = {};
        auto plan = Plan(p, req, why);
        if (!plan || sequence_ == std::numeric_limits<std::uint64_t>::max()) return std::nullopt;
        plan->token = ++sequence_;
        pending_ = *plan;
        request_ = req;
        return plan;
    }

    void TotemState::Cancel(std::uint64_t token) noexcept
    {
        if (token == pending_.token) pending_ = {};
    }

    std::optional<TotemPlan> TotemState::Revalidate(std::uint64_t token, const P& p, const TotemPlacement& current) const
    {
        if (!token || pending_.token != token || request_.owner != current.owner || request_.source != current.source ||
            request_.kind != current.kind || DistanceSquared(request_.position, current.position) != 0 ||
            current.power < pending_.power || current.endurance < pending_.endurance) return std::nullopt;

        // Do not spend newly gained Power charges in place of the agreed Endurance charges.
        auto payable = current;
        payable.power = pending_.power;
        auto plan = Plan(p, payable);
        // A slot can open during placement. Never evict a different actor, or spend the
        // original replacement's reservation when it is no longer being replaced.
        if (!plan || (plan->replaceId && plan->replaceId != pending_.replaceId) ||
            plan->spirit != pending_.spirit || plan->mana != pending_.mana || plan->seconds != pending_.seconds ||
            plan->endurance != pending_.endurance || plan->power != pending_.power) return std::nullopt;
        plan->token = token;
        return plan;
    }

    std::uint64_t TotemState::Commit(std::uint64_t token, const P& p, const TotemPlacement& current, bool spawnedAndPaid)
    {
        const auto plan = spawnedAndPaid ? Revalidate(token, p, current) : std::nullopt;
        if (!plan) {
            Cancel(token);
            return 0;
        }
        TotemEntry t{};
        t.id = token;
        t.owner = current.owner;
        t.source = current.source;
        t.kind = current.kind;
        t.position = current.position;
        t.maxLife = t.life = current.ownerMaxLife * 0.25 * Factor(p.lifePct);
        t.remaining = p.Duration();
        t.mana = kStartingMana;
        t.spirit = pending_.spirit;
        t.placementMana = pending_.mana;
        t.paidEndurance = pending_.endurance;
        t.spentEndurance = t.paidEndurance > 0;
        t.paidPower = pending_.power;
        if (plan->replaceId) Remove(plan->replaceId);
        data_.entries[data_.count] = t;
        lastShots_[data_.count] = latestShot_;
        ++data_.count;
        data_.recentSeconds = kRecent;
        Cancel(token);
        return t.id;
    }

    unsigned TotemPresence::ReservedSpirit(const P& p) const noexcept
    {
        return p.Bond() ? count * kSpiritPerTotem : 0;
    }

    unsigned TotemPresence::Reconcile(const P& p, double budget) noexcept
    {
        if (!p.enabled) {
            *this = {};
            return 0;
        }
        const auto drop = [&](auto predicate) {
            const auto end = slots.begin() + count;
            const auto last = std::remove_if(slots.begin(), end, predicate);
            count = static_cast<unsigned>(last - slots.begin());
            std::fill(last, end, Slot{});
        };
        if (p.deathDelay <= 0) drop([](const Slot& slot) { return !slot.alive; });
        while (const auto excess = OldestExcess(Active(), p))
            drop([&](const Slot& slot) { return slot.id == excess; });
        const auto requested = ReservedSpirit(p);
        if (!std::isfinite(budget)) budget = 0;
        while (count && ReservedSpirit(p) > std::max(0.0, budget)) {
            const auto oldest = slots.front().id;
            drop([&](const Slot& slot) { return slot.id == oldest; });
        }
        return requested;
    }

    void TotemState::Reconcile(const P& p, double spiritBudget)
    {
        if (!p.enabled) {
            Reset();
            return;
        }
        auto kept = Presence({}, 0);
        kept.Reconcile(p, spiritBudget);
        for (std::size_t i = data_.count; i > 0; --i) {
            auto& t = data_.entries[i - 1];
            if (std::ranges::find(kept.Active(), t.id, &TotemPresence::Slot::id) == kept.Active().end())
                Remove(t.id);
            else
                t.spirit = p.Bond() ? kSpiritPerTotem : 0;
        }
    }

    bool TotemState::Restore(const TotemSave& saved, const P& p, std::uint32_t owner, double spiritBudget,
        std::array<std::uint64_t, kMaxTotems>* restored)
    {
        if (restored) restored->fill(0);
        // Save() returns a reference, so snapshot before Reset even for state.Restore(state.Save(), ...).
        auto copy = saved;
        Reset();
        if (copy.count > kMaxTotems || !std::isfinite(copy.recentSeconds) ||
            copy.recentSeconds < 0 || copy.recentSeconds > kRecent) return false;
        auto next = sequence_;
        for (std::size_t i = 0; i < copy.count; ++i) {
            const auto& t = copy.entries[i];
            if (!t.id || !owner || t.owner != owner || t.kind >= K::Count || (t.kind == K::Spell && !t.source) ||
                !Finite(t.position) || !std::isfinite(t.maxLife) || t.maxLife <= 0 || !std::isfinite(t.life) ||
                t.life < 0 || t.life > t.maxLife || !std::isfinite(t.remaining) || t.remaining <= 0 ||
                !std::isfinite(t.age) || t.age < 0 || !std::isfinite(t.mana) || t.mana < 0 || t.mana > kStartingMana ||
                !std::isfinite(t.cooldown) || t.cooldown < 0 || t.cooldown > 1 || !std::isfinite(t.grace) ||
                t.grace < 0 || t.grace > 6 || t.grace > t.remaining || (t.Alive() != (t.grace == 0)) ||
                (t.placementMana != 0 && t.placementMana != 10) || (t.spirit != 0 && t.spirit != kSpiritPerTotem) ||
                t.paidPower > 3 || t.paidEndurance > 3 || t.paidPower + t.paidEndurance > 3 ||
                t.spentEndurance != (t.paidEndurance != 0)) return false;
            for (std::size_t j = 0; j < i; ++j)
                if (copy.entries[j].id == t.id) return false;
            next = std::max(next, t.id);
        }
        if (next >= std::numeric_limits<std::uint64_t>::max() - copy.count) return false;
        sequence_ = next;
        data_ = copy;
        for (std::size_t i = 0; i < data_.count; ++i) data_.entries[i].id = ++sequence_;
        Reconcile(p, spiritBudget);
        // Preserve the original slot even when a dead entry in the middle lost its grace passive.
        if (restored) {
            for (const auto& t : Active())
                (*restored)[static_cast<std::size_t>(t.id - next - 1)] = t.id;
        }
        return true;
    }

    void TotemState::Advance(const P& p, double seconds)
    {
        if (!p.enabled) {
            Reset();
            return;
        }
        if (!std::isfinite(seconds) || seconds <= 0) return;
        data_.recentSeconds = std::max(0.0, data_.recentSeconds - seconds);
        for (std::size_t i = data_.count; i > 0; --i) {
            auto& t = data_.entries[i - 1];
            t.age += seconds;
            t.remaining -= seconds;
            t.cooldown = std::max(0.0, t.cooldown - seconds);
            if (!t.Alive()) t.grace -= seconds;
            if (t.remaining <= 0 || (!t.Alive() && (t.grace <= 0 || p.deathDelay <= 0))) {
                Remove(t.id);
                continue;
            }
            if (t.Alive() && p.regenPct > 0)
                t.life = std::min(t.maxLife, t.life + t.maxLife * p.regenPct * seconds / 100.0);
        }
    }

    TotemPresence TotemState::Presence(TotemPosition owner, double unitsPerMetre, double presenceMetres) const noexcept
    {
        TotemPresence result{};
        result.recent = data_.recentSeconds > 0;
        const bool valid = Finite(owner) && std::isfinite(unitsPerMetre) && unitsPerMetre > 0 &&
            std::isfinite(presenceMetres) && presenceMetres >= 0;
        const auto nearby = unitsPerMetre * presenceMetres;
        const auto aura = unitsPerMetre * 4;
        for (const auto& t : Active()) {
            const auto d2 = valid ? DistanceSquared(t.position, owner) : 0;
            result.slots[result.count++] = { t.id, t.kind, t.Alive(), valid && d2 <= nearby * nearby, valid && d2 <= aura * aura };
        }
        return result;
    }

    TotemOwnerBonuses TotemState::OwnerBonuses(const P& p, TotemPosition owner,
        double unitsPerMetre, double presenceMetres) const noexcept
    {
        return Presence(owner, unitsPerMetre, presenceMetres).Bonuses(p);
    }

    TotemOwnerBonuses TotemPresence::Bonuses(const P& p) const noexcept
    {
        if (!p.enabled || restoring) return {};
        auto result = count ? p.whilePresent : B{};
        if (recent) {
            result.attackSpeedPct += p.recentSpeedPct;
            result.castSpeedPct += p.recentSpeedPct;
        }
        std::array<bool, static_cast<std::size_t>(K::Count)> seen{};
        for (const auto& t : Active()) {
            if (t.nearby) {
                result.armourEvasionPct += p.nearbyArmourEvasionPct;
                result.attackDamagePct += p.nearbyAttackDamagePct;
            }
            const auto key = static_cast<std::size_t>(t.kind);
            if (!p.embankments || !t.inAura || seen[key]) continue;
            seen[key] = true;
            // 1.0.1 KeywordPopups.TacticianTotemBuff. Aura type is fixed by the installed totem, not held gear.
            switch (t.kind) {
            case K::Artillery:
                result.attackSpeedPct += 20;
                result.castSpeedPct += 20;
                break;
            case K::Siege: result.immobilisedMorePct += 25; break;
            case K::Mortar: result.fireGainPct += 25; break;
            case K::Shockwave: result.areaPct += 30; break;
            case K::Warrior: result.gloryIncPct += 40; break;
            case K::Effigy: result.dotIncPct += 40; break;
            case K::Spell: result.critChanceIncPct += 50; break;
            default: break;
            }
        }
        return result;
    }

    double TotemState::LoseLife(const P& p, TotemEntry& t, double amount)
    {
        if (!t.Alive()) return 0;
        const double floor = p.preventRecentDeath && t.age < kRecent ? std::min(1.0, t.life) : 0.0;
        const double lost = std::clamp(amount, 0.0, t.life - floor);
        t.life -= lost;
        if (t.life <= 0) {
            t.grace = std::min(p.deathDelay, t.remaining);
            if (t.grace <= 0) Remove(t.id);
        }
        return lost;
    }

    double TotemState::Hit(const P& p, std::uint64_t id, double damage, DamageType type,
        double evasionPct, double rollPct)
    {
        if (!p.enabled || !std::isfinite(damage) || damage <= 0 || type >= DamageType::Count ||
            !std::isfinite(evasionPct) || !std::isfinite(rollPct) || rollPct < 0 || rollPct > 100 ||
            rollPct < std::clamp(evasionPct, 0.0, 100.0) || evasionPct >= 100) return 0;
        // PoB 0.26 CalcSetup.lua: 40 base elemental, 20 chaos, 75 resistance limit.
        double reduction = 20;
        if (type == DamageType::Physical) reduction = std::clamp(p.physicalReductionPct, 0.0, 90.0);
        else if (type != DamageType::Chaos)
            reduction = std::min(40 + p.elementalResist, std::min(90.0, 75 + p.maxElementalResist));
        for (std::size_t i = 0; i < data_.count; ++i)
            if (data_.entries[i].id == id) return LoseLife(p, data_.entries[i], damage * (100 - reduction) / 100);
        return 0;
    }

    double TotemState::Redirect(const P& p, TotemPosition owner, double damage, bool isHit)
    {
        if (!p.enabled || !isHit || !Finite(owner) || !std::isfinite(damage) || damage <= 0 || p.redirectPct <= 0)
            return 0;
        TotemEntry* nearest{};
        double best = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < data_.count; ++i) {
            auto& t = data_.entries[i];
            if (!t.Alive()) continue;
            const auto d2 = DistanceSquared(t.position, owner);
            if (d2 < best) {
                nearest = &t;
                best = d2;
            }
        }
        return nearest ? LoseLife(p, *nearest, damage * (std::min(100.0, p.redirectPct) / 100.0)) : 0.0;
    }

    std::optional<TotemShot> TotemState::Preview(const P& p, std::uint64_t id,
        std::uint64_t directShot, double rage) const
    {
        if (!p.enabled || p.manual != (directShot != 0) || !std::isfinite(rage) ||
            (directShot && directShot < latestShot_)) return std::nullopt;
        const auto* t = Find(id);
        if (!t || t->cooldown > 0 || t->mana < p.SkillCost() ||
            (directShot && directShot <= lastShots_[t - data_.entries.data()])) return std::nullopt;
        TotemShot shot{};
        shot.id = id;
        shot.source = t->source;
        shot.kind = t->kind;
        shot.origin = t->position;
        shot.rangeMetres = 8;
        const double stacks = std::max(0.0, rage);
        const bool ballista = IsBallista(t->kind);
        shot.increasedDamagePct = p.damagePct + p.damagePerRagePct * stacks + (ballista ? p.ballistaDamagePct : 0);
        shot.damageFactor = TotemShot::baseFactor * Factor(shot.increasedDamagePct);
        shot.stunIncPct = p.stunPerRagePct * stacks;
        if (ballista) {
            shot.critBonusIncPct = p.ballistaCritBonusPct;
            shot.immobilisationIncPct = p.ballistaImmobilisationPct;
        }
        if (IsMeleeTotem(t->kind)) {
            shot.explosionChancePct = p.meleeExplosionChancePct;
            shot.explosionLifePct = p.meleeExplosionLifePct;
        }
        const auto radius = std::sqrt(Factor(p.areaPct));
        switch (t->kind) {
        case K::Mortar: shot.radiusMetres = 2 * radius; break;
        case K::Shockwave: shot.rangeMetres = shot.radiusMetres = 3 * radius; break;
        case K::Warrior: shot.rangeMetres = 2; break;
        case K::Effigy: shot.damageOverTime = true; break;
        default: break;
        }
        return shot;
    }

    std::optional<TotemShot> TotemState::Fire(const P& p, std::uint64_t id,
        std::uint64_t directShot, bool delivered, double rage)
    {
        const auto shot = Preview(p, id, directShot, rage);
        const auto* found = Find(id);
        if (!found || p.manual != (directShot != 0)) return std::nullopt;
        const auto index = static_cast<std::size_t>(found - data_.entries.data());
        // Even a signal received while cooling down, out of mana or without a valid target is consumed.
        if (directShot) {
            latestShot_ = std::max(latestShot_, directShot);
            lastShots_[index] = std::max(lastShots_[index], directShot);
        }
        if (!shot || !delivered) return std::nullopt;
        auto& t = data_.entries[index];
        t.mana = std::max(0.0, t.mana - p.SkillCost());
        t.cooldown = p.Interval(t.kind);
        return shot;
    }
}
