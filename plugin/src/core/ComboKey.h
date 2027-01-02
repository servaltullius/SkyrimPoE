#pragma once

#include "core/SaveRecordState.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <utility>

// 포효 키를 누른 채 공격 버튼을 눌러 스킬을 더 쓰는 규칙(결정 595)과, 다음 공격 한 번만 다른 스킬로 내는 규칙(결정 596). 엔진은 모른다.
namespace SkyrimPoE::Core
{
    enum class ComboSide : std::uint8_t { Left, Right };
    inline constexpr std::array kComboInputs{ SkillInputSlot::ComboLeft, SkillInputSlot::ComboRight };

    [[nodiscard]] constexpr bool IsComboInput(SkillInputSlot input) noexcept
    {
        return input == SkillInputSlot::ComboLeft || input == SkillInputSlot::ComboRight;
    }

    // 버튼 사건을 차례로 받아, 게임에서 감출지와 무엇을 낼지 정한다.
    class ComboKey
    {
    public:
        struct Result
        {
            bool hide{};                    // 게임과 다른 모드에 알리지 않는다
            bool solo{};                    // 포효 키만 눌렀다 뗐다. 장착한 파워를 쓴다
            std::optional<ComboSide> fire;  // 이 쪽의 스킬을 쓴다
        };

        // first는 누르기 시작한 사건, ready는 지금 포효 키를 조합으로 써도 되는지다.
        Result Shout(bool pressed, bool first, bool ready) noexcept
        {
            if (pressed) {
                if (first) {
                    held_ = open_ = ready;
                    spent_ = false;
                }
                return { .hide = held_ };
            }
            const bool was = held_;
            held_ = open_ = false;
            return { .hide = was, .solo = was && !spent_ };
        }

        // assigned는 그 쪽에 스킬이 있는지다. 없으면 원래 공격이 나간다.
        Result Attack(ComboSide side, bool pressed, bool first, bool assigned) noexcept
        {
            auto& hidden = hidden_[static_cast<std::size_t>(side)];
            if (pressed && first) hidden = false;  // 앞의 뗌을 놓쳤어도 새 누름은 새로 본다
            if (hidden) {
                hidden = pressed;
                return { .hide = true };
            }
            // 포효 키보다 먼저 누르고 있던 버튼은 하던 공격을 잇는다.
            if (!open_ || !pressed || !first || !assigned) return {};
            hidden = spent_ = true;
            return { .hide = true, .fire = side };
        }

        // 메뉴가 열리거나 죽었다. 감춘 누름의 뗌은 끝까지 감추되, 포효 키를 다시 누를 때까지 아무것도 쓰지 않는다.
        void Cancel() noexcept
        {
            spent_ = true;
            open_ = false;
        }
        void Reset() noexcept { *this = {}; }

    private:
        bool held_{};   // 포효 키의 누름을 감추고 있다
        bool open_{};   // 공격 버튼을 조합으로 받는다
        bool spent_{};  // 떼도 장착한 파워를 쓰지 않는다
        std::array<bool, 2> hidden_{};
    };

    // 다음 공격 한 번만 다른 칸이 맡는다. 아직 쓰지 않은 지정과 지금 휘두르는 공격에 쓴 지정을 따로 둔다.
    // 근접 공격은 맞을 때도 칸을 다시 찾으므로, 휘두르는 동안 다음 것을 지정해도 앞의 공격은 제 스킬로 맞아야 한다.
    class NextAttack
    {
    public:
        static constexpr double kSettleSec = 1.0;  // 공격 동작이 끝난 뒤 늦은 적중을 기다리는 시간

        struct Pick
        {
            SkillInputSlot input = SkillInputSlot::NormalAttack;
            std::uint8_t slot = kUnassignedSkillSlot;
            std::uint64_t instance{};
        };

        void Choose(const Pick& pick) noexcept { waiting_ = pick; }
        void Forget() noexcept { waiting_.reset(); }
        void Clear() noexcept { *this = {}; }

        // 아직 쓰지 않은 지정
        [[nodiscard]] const std::optional<Pick>& Waiting() const noexcept { return waiting_; }
        // 지금의 공격을 지정한 스킬이 맡았다. 활은 쏘기 전까지의 지정이다.
        [[nodiscard]] bool Claims(SkillInputSlot input) const noexcept
        {
            if (input == SkillInputSlot::BowRelease) return Waits(input);
            return std::ranges::any_of(swings_, [&](const auto& swing) { return swing && swing->pick.input == input; });
        }
        [[nodiscard]] bool Waits(SkillInputSlot input) const noexcept { return waiting_ && waiting_->input == input; }

        // 근접 공격을 시작했다. 앞의 공격에 쓴 지정은 여기서 끝난다. 이번 공격이 지정을 썼으면 참이다.
        bool Start(SkillInputSlot input, double now) noexcept
        {
            auto& swing = swings_[input == SkillInputSlot::PowerAttack];
            swing.reset();
            if (!Waits(input)) return false;
            swing = Swing{ *waiting_, now };
            waiting_.reset();
            return true;
        }
        // 활을 쏜다. 정한 것이 화살에 실려 가므로 바로 끝난다.
        std::optional<Pick> TakeShot() noexcept
        {
            return Waits(SkillInputSlot::BowRelease) ? std::exchange(waiting_, std::nullopt) : std::nullopt;
        }
        // 강공격 한 번이 3초 넘게 이어 때리는 무기도 있다. 그래서 시작한 뒤의 시간이 아니라 동작이 끝난 뒤의 시간을 잰다.
        void Expire(double now, bool attacking) noexcept
        {
            for (auto& swing : swings_) {
                if (!swing) continue;
                if (attacking) swing->seenAt = now;
                else if (now - swing->seenAt > kSettleSec) swing.reset();
            }
        }
        // 그사이 바뀐 젬의 지정을 버린다.
        template <class F>
        void Keep(F&& stillThere)
        {
            if (waiting_ && !stillThere(*waiting_)) waiting_.reset();
            for (auto& swing : swings_)
                if (swing && !stillThere(swing->pick)) swing.reset();
        }
        // 지금의 공격과 다음 발사에 쓸 배정. 아직 시작하지 않은 근접 공격의 지정은 넣지 않는다.
        [[nodiscard]] InputAssignments Apply(InputAssignments assignments) const noexcept
        {
            if (Waits(SkillInputSlot::BowRelease)) assignments[static_cast<std::size_t>(SkillInputSlot::BowRelease)] = waiting_->slot;
            for (const auto& swing : swings_)
                if (swing) assignments[static_cast<std::size_t>(swing->pick.input)] = swing->pick.slot;
            return assignments;
        }

    private:
        struct Swing
        {
            Pick pick;
            double seenAt{};  // 공격을 시작했거나 아직 공격하고 있던 마지막 때
        };
        std::optional<Pick> waiting_;
        std::array<std::optional<Swing>, 2> swings_;  // 일반 공격, 강공격
    };
}
