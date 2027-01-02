#include "core/ColdBow.h"

#include "core/ComboKey.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        bool Positive(double value) noexcept { return std::isfinite(value) && value > 0; }
    }

    std::optional<FreezingMarkSkill> ReadFreezingMarkSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses, std::uint8_t quality)
    {
        if (pack.Generation() != 1 || level < 1 || level > kMaxGemLevel) return {};
        const auto* def = pack.FindGem("gem.FreezingMark", 1, quality);
        const auto* row = def ? def->GetCalculationRow(def->CalculationLevel(level, bonuses)) : nullptr;
        if (!row) return {};
        FreezingMarkSkill skill{
            row->GetStat("base_skill_effect_duration") / 1000.0,
            row->GetStat("base_secondary_skill_effect_duration") / 1000.0,
            row->GetStat("freezing_mark_damage_buff_damage_%_to_gain_as_cold"),
            row->GetStat("freezing_mark_hit_damage_freeze_multiplier_+%_final") };
        if (!Positive(skill.durationSec) || !Positive(skill.buffDurationSec) || !Positive(skill.gainColdPct) ||
            !Positive(skill.freezeMorePct)) return {};
        return skill;
    }

    void BowMarks::Prune()
    {
        std::erase_if(cold_, [&](const auto& mark) {
            return std::ranges::find(All(), mark.actor, &MarkState::Mark::actor) == All().end();
        });
    }

    bool BowMarks::Apply(std::uint32_t actor, double seconds, double critBonusPct, unsigned limit,
        std::optional<FreezingMarkSkill> freezing)
    {
        if (!actor || !limit || !Positive(seconds) || (freezing ?
            !Positive(freezing->buffDurationSec) || !Positive(freezing->freezeMorePct) || !Positive(freezing->gainColdPct)
            : !Positive(critBonusPct))) return false;
        Remove(actor);
        marks_.Apply(actor, seconds, freezing ? 0.0 : critBonusPct, limit);
        Prune();
        if (freezing) cold_.push_back({actor, ++serial_, *freezing});
        if (actor != buff_.actor) buff_ = {};
        return true;
    }

    void BowMarks::Advance(double dt)
    {
        if (!Positive(dt)) return;
        marks_.Advance(dt);
        Prune();
        if ((buff_.seconds -= dt) <= 0) buff_ = {};
    }

    void BowMarks::Remove(std::uint32_t actor)
    {
        if (marks_.Remove(actor)) Prune();
    }

    bool BowMarks::ConsumeCrit(std::uint32_t actor)
    {
        return CritBonusPct(actor) > 0.0 && marks_.Consume(actor);
    }

    FreezeMarkHit BowMarks::BeforeFreeze(std::uint32_t actor) const noexcept
    {
        const auto it = std::ranges::find(cold_, actor, &ColdMark::actor);
        return it == cold_.end() ? FreezeMarkHit{} : FreezeMarkHit{it->serial, it->skill.freezeMorePct};
    }

    bool BowMarks::ConsumeFreeze(std::uint32_t actor, FreezeMarkHit hit)
    {
        const auto it = std::ranges::find(cold_, actor, &ColdMark::actor);
        if (it == cold_.end() || it->serial != hit.serial || !marks_.Consume(actor)) return false;
        buff_ = {actor, it->skill.buffDurationSec, it->skill.gainColdPct};
        cold_.erase(it);
        return true;
    }

    bool SnipeRelease::Perfect(const SnipeStats& stats) const noexcept
    {
        return fullyDrawn && std::isfinite(drawnSec) && drawnSec + 1e-9 >= stats.minimumSec &&
            heldAtFullSec >= 0 && heldAtFullSec < stats.windowSec - 1e-9;
    }

    bool SnipeDraw::Observe(Phase phase, std::uint32_t weapon, std::uint64_t epoch, double now) noexcept
    {
        if (phase == Phase::Idle || !weapon || !std::isfinite(now)) {
            *this = {};
            return false;
        }
        if (weapon != weapon_ || epoch != epoch_ || now < started_ ||
            (phase == Phase::Drawing && phase_ != Phase::Drawing)) *this = {};
        if (phase_ == Phase::Idle) {
            if (phase != Phase::Drawing) return false;
            started_ = now;
            weapon_ = weapon;
            epoch_ = epoch;
        }
        if (phase_ == Phase::Releasing) return false;
        phase_ = phase;
        if (phase == Phase::Releasing) released_ = now;
        if (phase != Phase::Full || fullyDrawn_) return false;
        full_ = now;
        fullyDrawn_ = true;
        return true;
    }

    SnipeRelease SnipeDraw::Release(std::uint32_t weapon, std::uint64_t epoch, double now) noexcept
    {
        const auto draw = std::exchange(*this, {});
        if (draw.phase_ == Phase::Idle || !weapon || draw.weapon_ != weapon || epoch != draw.epoch_ ||
            !std::isfinite(now) || now < draw.started_) return {};
        const auto end = draw.phase_ == Phase::Releasing ? draw.released_ : now;
        return {end - draw.started_, draw.fullyDrawn_ ? end - draw.full_ : 0.0, draw.fullyDrawn_};
    }

    ResolvedInput ResolveBowRelease(const InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, bool bolt, bool sneaking,
        const InputReadinessCheck& readiness, const DataPack& pack)
    {
        constexpr auto input = SkillInputSlot::BowRelease;
        const WeaponClassification weapon{bolt ? SkyrimWeaponKind::Crossbow : SkyrimWeaponKind::Bow};
        auto selected = ResolveInput(assignments, slots, input, weapon, readiness, pack);
        if (!sneaking || !selected.slotIndex || selected.gemId == "gem.Snipe" ||
            selected.disabledReason != InputDisabledReason::None) return selected;
        // Keep the saved assignment and any disabled manual selection. Snipe has priority
        // over a second equipped bow attack. A grenade can prime a normal crossbow shot.
        const std::array<std::string_view, 2> choices = bolt ?
            std::array<std::string_view, 2>{selected.gemId == "gem.OilGrenade" ? "gem.IncendiaryShot" : "gem.OilGrenade", ""} :
            std::array<std::string_view, 2>{"gem.Snipe", selected.gemId == "gem.TornadoShot" ? "gem.GasArrow" : "gem.TornadoShot"};
        auto temporary = assignments;
        for (const auto id : choices) {
            if (id.empty() || selected.gemId == id) continue;
            for (std::size_t i = 0; i < slots.size(); ++i) {
                if (!slots[i].occupied || slots[i].gem.gemId != id) continue;
                // 조합에 둔 스킬은 그 버튼을 눌렀을 때만 나간다.
                if (std::ranges::any_of(kComboInputs, [&](SkillInputSlot combo) { return assignments[static_cast<std::size_t>(combo)] == i; })) continue;
                temporary[static_cast<std::size_t>(input)] = static_cast<std::uint8_t>(i);
                auto alternate = ResolveInput(temporary, slots, input, weapon, readiness, pack);
                if (alternate.slotIndex && alternate.disabledReason == InputDisabledReason::None) return alternate;
            }
        }
        return selected;
    }

    std::optional<std::uint8_t> RainMotionSlot(const InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, bool bolt, bool sneaking,
        const InputReadinessCheck& readiness, const DataPack& pack)
    {
        const auto input = ResolveBowRelease(assignments, slots, bolt, sneaking, readiness, pack);
        if (input.disabledReason != InputDisabledReason::None ||
            input.gemId != (bolt ? "gem.HailstormRounds" : "gem.RainOfArrows")) return {};
        return input.slotIndex;
    }
}
