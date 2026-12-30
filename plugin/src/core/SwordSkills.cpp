#include "core/SwordSkills.h"

#include "core/DataPack.h"
#include "core/PowerSkills.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace SkyrimPoE::Core::SwordSkills
{
    namespace
    {
        constexpr double kMissing = std::numeric_limits<double>::quiet_NaN();

        template <typename... T>
        bool Positive(T... values)
        {
            return ((std::isfinite(values) && values > 0) && ...);
        }

        unsigned Count(double value)
        {
            return value >= 1 && value <= 255 && value == std::floor(value) ? static_cast<unsigned>(value) : 0;
        }
    }

    void Parry::Apply(double now, Blade held) noexcept
    {
        if (held.Valid() && now >= 0 && std::isfinite(now)) until = now + 2.0;
    }

    double Parry::Multiplier(double now, Blade held) const noexcept
    {
        return held.Valid() && Active(now) ? 1.5 : 1.0;
    }

    bool Parry::Consume(double now, Blade held) noexcept
    {
        if (!held.Valid() || !Active(now)) return false;
        until = 0;
        return true;
    }

    void Swing::Start(std::uint64_t gem, double now, Blade held, std::uint64_t order) noexcept
    {
        *this = held.Valid() && gem && now >= 0 && std::isfinite(now) ? Swing{ gem, now + 3.0, false, held, order } : Swing{};
    }

    bool Swing::Try(std::uint64_t gem, double now, Blade held, std::uint64_t order) noexcept
    {
        if (order != serial || !gem || gem != instance || !(now >= 0 && now < until) || attempted ||
            !held.Valid() || held != blade) return false;
        attempted = true;
        return true;
    }

    SwingHistory::Ticket SwingHistory::Begin(bool left, bool power, bool enginePair) noexcept
    {
        // A native simultaneous attack owns both hands but pays for the skill on the right once.
        if (enginePair) {
            left = false;
            slots_[1][power] = {};
            if (power) slots_[1][0] = {};
        }
        if (power) slots_[left][0] = {};  // AttackStart promoted to AttackPowerStart.
        auto& entry = slots_[left][power];
        entry = {};
        entry.swing.serial = ++revision_;
        entry.enginePair = enginePair;
        return { revision_, revision_, left, power, enginePair };
    }

    void SwingHistory::Arm(Ticket start, std::uint64_t gem, double now, Blade held) noexcept
    {
        auto& swing = slots_[start.left][start.power].swing;
        if (start.order == swing.serial && start.order > committed_ && !swing.instance)
            swing.Start(gem, now, held, start.order);
    }

    std::optional<SwingHistory::Ticket> SwingHistory::Pending(bool left, bool power, double now) const noexcept
    {
        const auto& entry = slots_[left][power];
        const auto& swing = entry.swing;
        if (!swing.instance || swing.attempted || swing.serial <= committed_ || !(now >= 0 && now < swing.until))
            return {};
        return Ticket{ swing.serial, revision_, left, power, entry.enginePair };
    }

    bool SwingHistory::Try(Ticket hit, std::uint64_t gem, double now, Blade held) noexcept
    {
        return hit.revision == revision_ && hit.order > committed_ &&
            slots_[hit.left][hit.power].swing.Try(gem, now, held, hit.order);
    }

    bool SwingHistory::CanCommit(Ticket hit) const noexcept
    {
        const auto& swing = slots_[hit.left][hit.power].swing;
        return hit.revision == revision_ && hit.order == swing.serial && swing.attempted && hit.order > committed_;
    }

    bool SwingHistory::Commit(Ticket hit) noexcept
    {
        if (!CanCommit(hit)) return false;
        committed_ = hit.order;
        return true;
    }

    void SwingHistory::Reset() noexcept
    {
        slots_ = {};
        committed_ = ++revision_;
    }

    std::optional<Engage> Engage::Read(const SkillEffectDefinition& def, std::uint8_t level)
    {
        const auto* first = def.FindStatSet(1);
        const auto* second = def.FindStatSet(2);
        const auto* burst = second ? second->GetLevel(level) : nullptr;
        const auto* row = def.GetCalculationRow(level);
        if (def.id != kEngage || !row || !first || !burst || !burst->baseMultiplier) return {};
        const auto stat = [&](const char* key) { return first->GetEffectiveStat(level, key, kMissing); };
        Engage out{
            row->baseMultiplier, *burst->baseMultiplier,
            second->GetEffectiveStat(level, "active_skill_base_area_of_effect_radius"),
            stat("active_skill_hit_damage_stun_multiplier_+%_final"),
            1 + stat("active_skill_knockback_distance_+%_final") / 100,
            1 + stat("active_skill_knockback_distance_+%_final_while_dual_wielding") / 100,
            1 + stat("active_skill_damage_+%_final_while_dual_wielding") / 100,
            Count(stat("consume_parry_debuff_on_hit_to_gain_X_frenzy_charges"))
        };
        if (!Positive(out.attack, out.explosion, out.radius, out.stunMore, out.push, out.dualPush, out.dualDamage, out.charges)) return {};
        return out;
    }

    std::optional<Eviscerate> Eviscerate::Read(const SkillEffectDefinition& def, std::uint8_t level)
    {
        const auto* first = def.FindStatSet(1);
        const auto* row = def.GetCalculationRow(level);
        if (def.id != kEviscerate || !first || !row) return {};
        const auto stat = [&](const char* key) { return first->GetEffectiveStat(level, key, kMissing); };
        Eviscerate out{
            row->baseMultiplier, stat("eviscerate_base_zone_radius"),
            stat("eviscerate_radius_+%_per_kill"), stat("eviscerate_radius_+%_per_kill_maximum"),
            stat("skill_kill_zone_damage_+%_final_per_flicker"),
            1 + stat("eviscerate_attack_speed_+%_final_while_flickering") / 100,
            Count(stat("active_skill_requires_X_frenzy_charges")),
            Count(stat("eviscerate_number_of_flickers_per_frenzy_charges_consumed")),
            { Count(stat("eviscerate_additional_flickers_from_normal_kills")),
              Count(stat("eviscerate_additional_flickers_from_magic_kills")),
              Count(stat("eviscerate_additional_flickers_from_rare_and_unique_kills")) }
        };
        if (!Positive(out.attack, out.radius, out.radiusPerKill, out.radiusCap, out.morePerStrike,
                out.speed, out.perCharge, out.extra[0], out.extra[1], out.extra[2]) || out.minimum != 1) return {};
        return out;
    }

    bool Sequence::Start(const Eviscerate& data, unsigned charges, double attacksPerSecond) noexcept
    {
        if (!charges || charges > 255 || charges < data.minimum || !data.perCharge ||
            !Positive(data.speed, attacksPerSecond)) return false;
        const double period = 1 / (attacksPerSecond * data.speed);
        if (!Positive(period)) return false;
        *this = { data, charges * data.perCharge - 1, 1, 0, period, period };
        return true;
    }

    void Sequence::Kill(MonsterRarity rarity, bool unique) noexcept
    {
        remaining += skill.extra[unique || rarity == MonsterRarity::Rare ? 2 : rarity == MonsterRarity::Magic ? 1 : 0];
        ++kills;
    }

    double Sequence::NextDamage() const noexcept
    {
        return 1.0 + strikes * skill.morePerStrike / 100;
    }

    double Sequence::Radius() const noexcept
    {
        return skill.radius * (1 + std::min(skill.radiusCap, skill.radiusPerKill * kills) / 100);
    }

    bool Sequence::Due(double seconds) noexcept
    {
        if (!remaining || !Positive(seconds)) return false;
        delay -= seconds;
        return delay <= 1e-9;
    }

    void Sequence::Strike() noexcept
    {
        if (!remaining) return;
        --remaining;
        ++strikes;
        // One move per update, even if the main thread stalled.
        delay = std::clamp(delay + interval, interval * 0.5, interval);
    }

    std::optional<Sandblast> Sandblast::Read(const SkillEffectDefinition& def, std::uint8_t level,
        double areaMult, double durationMult)
    {
        const auto* first = def.FindStatSet(1);
        const auto* second = def.FindStatSet(2);
        const auto* diskRow = second ? second->GetLevel(level) : nullptr;
        if (def.id != kSandblast || !first || !diskRow || !diskRow->baseMultiplier) return {};
        const auto stat = [&](const char* key) { return second->GetEffectiveStat(level, key, kMissing); };
        Sandblast out;
        out.cost = first->GetEffectiveStat(level, "active_skill_requires_X_glory");
        out.gloryPerPower = first->GetEffectiveStat(level, "active_skill_generates_mp_%_glory_per_attack_hit") / 100;
        out.uniqueMult = 1 + first->GetEffectiveStat(level, "glory_generated_from_unique_monsters_+%_final", kMissing) / 100;
        out.perMetre = stat("sand_vortex_duration_+%_final_per_newly_created_disk_radius") / 100;
        out.cap = stat("sand_vortex_maximum_duration_+%_final_per_newly_created_disk_radius") / 100;
        auto& disk = out.disk;
        disk.attackMultiplier = *diskRow->baseMultiplier;
        disk.areaMultiplier = areaMult;
        disk.baseRadius = stat("active_skill_base_area_of_effect_radius");
        disk.finalMoreAreaPct = stat("sand_disk_final_area_of_effect_+%_final");
        disk.baseDurationMs = stat("base_skill_effect_duration");
        disk.durationMs = out.initialMs = disk.baseDurationMs * durationMult;
        disk.intervalMs = stat("sand_disk_hit_frequency_ms");
        if (stat("sand_disk_base_number_of_disks_to_create") != 1 || disk.finalMoreAreaPct != 0 ||
            !Positive(out.cost, out.gloryPerPower, out.uniqueMult, out.perMetre, out.cap,
                disk.attackMultiplier, areaMult, disk.baseRadius, disk.durationMs, disk.intervalMs) ||
            !(disk.durationMs * (1 + out.cap) / disk.intervalMs < std::numeric_limits<std::uint32_t>::max())) return {};
        return out;
    }

    bool Sandblast::Extend(double radiusPoe) noexcept
    {
        if (disk.Expired() || !Positive(initialMs, radiusPoe, perMetre, cap)) return false;
        // 10 client distance units = 1 m. Bound the total extension, never reset the pulse clock.
        const auto before = disk.durationMs;
        disk.durationMs = std::min(initialMs * (1 + cap), before + initialMs * perMetre * radiusPoe / 10);
        return disk.durationMs > before;
    }

    double Sandblast::Glory(MonsterRarity rarity, bool unique) const noexcept
    {
        return gloryPerPower * MonsterPower(rarity, unique) * (unique ? uniqueMult : 1.0);
    }

    bool Walkable(double height, double fromHeight, double lastHeight) noexcept
    {
        return std::isfinite(height) && std::abs(height - fromHeight) <= 32 && std::abs(height - lastHeight) <= 16;
    }
}
