#pragma once

#include "core/DataPack.h"
#include "core/InputAssignment.h"
#include "core/SkillBuffs.h"

#include <optional>

namespace SkyrimPoE::Core
{
    struct FreezingMarkSkill
    {
        double durationSec{}, buffDurationSec{}, gainColdPct{}, freezeMorePct{};
    };

    [[nodiscard]] std::optional<FreezingMarkSkill> ReadFreezingMarkSkill(const DataPack& pack, std::uint8_t level,
        const SkillLevelBonuses& bonuses = {}, std::uint8_t quality = 0);

    // 두 징표는 같은 대상·개수 제한을 쓴다. 적중을 계산하는 도중 다시 건 징표는 이전 적중이 소모하지 않는다.
    struct FreezeMarkHit
    {
        std::uint64_t serial{};
        double morePct{};
        [[nodiscard]] double CombinedMore(double skillMorePct) const noexcept
        {
            return skillMorePct + morePct * (1.0 + skillMorePct / 100.0);
        }
    };

    class BowMarks
    {
    public:
        bool Apply(std::uint32_t actor, double seconds, double critBonusPct, unsigned limit,
            std::optional<FreezingMarkSkill> freezing = {});
        void Advance(double dt);
        void Remove(std::uint32_t actor);
        [[nodiscard]] bool ConsumeCrit(std::uint32_t actor);
        [[nodiscard]] FreezeMarkHit BeforeFreeze(std::uint32_t actor) const noexcept;
        [[nodiscard]] bool Freezing(std::uint32_t actor) const noexcept { return BeforeFreeze(actor).serial != 0; }
        [[nodiscard]] bool ConsumeFreeze(std::uint32_t actor, FreezeMarkHit hit);
        [[nodiscard]] double ColdRemaining() const noexcept { return buff_.seconds; }
        [[nodiscard]] double ColdGainPct() const noexcept { return buff_.gainColdPct; }
        [[nodiscard]] double CritBonusPct(std::uint32_t actor) const noexcept { return marks_.CritBonusPct(actor); }
        [[nodiscard]] const auto& All() const noexcept { return marks_.All(); }

    private:
        struct ColdMark
        {
            std::uint32_t actor{};
            std::uint64_t serial{};
            FreezingMarkSkill skill;
        };
        struct Buff
        {
            std::uint32_t actor{};
            double seconds{}, gainColdPct{};
        };
        void Prune();
        MarkState marks_;
        std::vector<ColdMark> cold_;
        std::uint64_t serial_{};
        Buff buff_;
    };

    struct SnipeBurst
    {
        double attackDamageMult{}, radiusSkyrim{}, coldFraction{};
    };
    struct SnipeStats
    {
        double minimumSec{}, windowSec{};
        SnipeBurst normal, frozen;
    };
    struct SnipeRelease
    {
        double drawnSec{}, heldAtFullSec{};
        bool fullyDrawn{};
        [[nodiscard]] bool Perfect(const SnipeStats& stats) const noexcept;
    };

    // 게임이 멈추는 동안에는 흘러가지 않는 활 시계. 한 번 놓은 당김은 다시 쓰지 않는다.
    class SnipeDraw
    {
    public:
        enum class Phase { Idle, Drawing, Full, Releasing };
        // 정시 구간에 들어가는 첫 갱신에만 참.
        bool Observe(Phase phase, std::uint32_t weapon, std::uint64_t epoch, double now) noexcept;
        [[nodiscard]] SnipeRelease Release(std::uint32_t weapon, std::uint64_t epoch, double now) noexcept;
    private:
        Phase phase_ = Phase::Idle;
        std::uint32_t weapon_{};
        std::uint64_t epoch_{};
        double started_{}, full_{}, released_{};
        bool fullyDrawn_{};
    };

    [[nodiscard]] ResolvedInput ResolveBowRelease(const InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, bool bolt, bool sneaking,
        const InputReadinessCheck& readiness, const DataPack& pack);

    // 실제로 발사할 칸에서만 화살비·우박의 모션을 연다.
    [[nodiscard]] std::optional<std::uint8_t> RainMotionSlot(const InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots, bool bolt, bool sneaking,
        const InputReadinessCheck& readiness, const DataPack& pack);
}
