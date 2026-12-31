#pragma once

#include "core/BowShotState.h"
#include "core/ReachGeometry.h"

#include <span>

// 파편 탄환. 볼트 하나가 관통하는 파편 여러 개로 흩어진다. 가운데 파편은 엔진이 쏜 볼트이고 나머지는 여기서 움직인다.
// 피해는 엔진 볼트의 것까지 모두 여기서 합쳐 준다.
namespace SkyrimPoE::Core
{
    struct FragmentTarget
    {
        std::uint32_t id = 0;
        ReachBody body;
        bool hostile = true;
    };

    struct LineContact
    {
        const FragmentTarget* target = nullptr;
        double distance = 0.0;
    };
    // at에서 direction으로 reach만큼 뻗은 선이 처음 닿는 몸. usable이 거짓인 대상은 지나친다.
    template <class Usable>
    [[nodiscard]] LineContact FirstContact(const ReachPoint& at, const ReachPoint& direction, double reach,
        std::span<const FragmentTarget> targets, Usable&& usable)
    {
        LineContact first;
        for (const auto& target : targets) {
            if (!usable(target)) continue;
            const auto contact = SegmentContact({ at, Along(at, direction, reach) }, target.body);
            if (!contact || (first.target && *contact * reach >= first.distance)) continue;
            first = { &target, *contact * reach };
        }
        return first;
    }

    struct Fragment
    {
        std::uint64_t shotId = 0;
        std::shared_ptr<const BowShotSnapshot> shot;
        BowArrowFlight flight;    // 남은 관통·갈래·연쇄와 이미 맞힌 적
        ReachPoint at, direction;
        double speed = 0.0;
        double reach = 0.0;       // 벽이나 사거리까지 남은 거리
        std::uint32_t aimed = 0;  // 볼트를 곧장 겨눈 상대. 적대하지 않아도 맞는다.
    };
    struct FragmentContact
    {
        std::uint32_t target = 0;
        BowArrowFlight flight;  // 맞은 순간의 비행 상태
        ReachPoint at;
        // 관통이 아니라 갈래나 연쇄로 이어지면 다음 파편의 상태. 이 파편은 여기서 끝난다.
        std::optional<BowArrowFlight> branch;
        bool pierced{};
    };

    // 파편을 seconds만큼 움직이고 지나간 순서대로 맞은 적을 contacts에 더한다. 계속 날아가면 참이다.
    // rollPct는 확률 관통에 쓰는 0~100 난수를 돌려준다.
    template <class Roll>
    [[nodiscard]] bool AdvanceFragment(Fragment& fragment, double seconds, std::span<const FragmentTarget> targets,
        Roll&& rollPct, std::vector<FragmentContact>& contacts)
    {
        double step = std::min(fragment.speed * seconds, fragment.reach);
        if (!(step > 0.0)) return false;
        const auto moveBy = [&](double distance) {
            fragment.at = Along(fragment.at, fragment.direction, distance);
            fragment.flight.travel.Advance(distance, 0.0);
            fragment.reach -= distance;
            step -= distance;
        };
        while (true) {
            const auto first = FirstContact(fragment.at, fragment.direction, step, targets, [&](const FragmentTarget& target) {
                return (target.hostile || target.id == fragment.aimed) &&
                    std::ranges::find(fragment.flight.alreadyHit, target.id) == fragment.flight.alreadyHit.end();
            });
            if (!first.target) {
                moveBy(step);
                return fragment.reach > 0.0;
            }
            moveBy(first.distance);
            const auto next = NextBowFlight(fragment.flight, first.target->id, rollPct());
            const bool pierces = next && next->kind == BowFlightKind::Pierce;
            contacts.push_back({ first.target->id, fragment.flight, fragment.at, pierces ? std::nullopt : next, pierces });
            if (!pierces) return false;
            fragment.flight = *next;
            if (!(step > 0.0)) return fragment.reach > 0.0;
        }
    }

    struct MergedFragments
    {
        BowArrowHit hit;  // 처음 닿은 파편
        std::uint32_t target = 0;
        bool aimed = false;
        double damage = 0.0;     // 치명타를 곱하기 전
        double hitDamage = 0.0;  // 연쇄 뒤의 증감까지 곱한 값. 상태 이상은 damage로 센다.
        double piercedEnemies = 0.0;  // 파편들이 관통한 적의 수를 hitDamage로 가중한 평균
        unsigned count = 0;
        double since = 0.0;
        // Only pellets ending at this target contribute to the cone behind it.
        struct Cone
        {
            unsigned count{};
            double damage{}, hitDamage{}, x{}, y{};
        } cone;
    };

    // 같은 발사의 파편이 한 적에게 거의 함께 맞으면 한 번의 적중으로 합친다(용어 설명의 '합체').
    class FragmentMerge
    {
    public:
        // 60fps에서 세 갱신. 바로 앞의 적을 덮친 파편이 속도 차이로 갈라져도 한 번으로 묶인다.
        static constexpr double kWindowSec = 0.05;
        void Add(const BowArrowHit& hit, std::uint32_t target, bool aimed, double now);
        [[nodiscard]] std::vector<MergedFragments> TakeDue(double now);
        void Clear() noexcept { pending_.clear(); }

    private:
        std::vector<MergedFragments> pending_;
    };

    // 파편의 방향. 표준 정규 난수를 받아 원본의 좌우 표준편차 8도로 흩뜨린다. 원본은 평면 게임이라 높낮이는
    // 겉모습일 뿐이므로, 서 있는 적을 넘기지 않을 만큼만 준다.
    [[nodiscard]] ReachPoint ScatterFragment(const ReachPoint& direction, double normalYaw, double normalPitch, double yawDegrees = 8.0) noexcept;

    // 동결을 소모한 파편이 일으키는 얼음 폭발. 같은 발사의 능력치와 보조를 쓰고 피해 배율과 원소만 바꾼다.
    [[nodiscard]] BowArrowHit FreezeShatterHit(const BowArrowHit& fragment);
}
