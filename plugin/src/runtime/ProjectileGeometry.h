#pragma once

#include "core/ReachGeometry.h"
#include "core/TotemCommands.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <vector>

namespace SkyrimPoE::Runtime::ProjectileGeometry
{
    inline constexpr float kChainSearchRadius = 700.0f;
    inline constexpr float kSpreadStepRad = 0.11f;
    inline constexpr float kForkAngleRad = static_cast<float>(std::numbers::pi / 3.0);
    // 갈래 발의 방향. 셋째는 추가 투사체 확률이 성공할 때만 쓴다.
    inline constexpr std::array kForkYaws{ -kForkAngleRad, kForkAngleRad, 0.0f };
    inline constexpr float kNativeRelaunchMargin = 14.0f;

    inline float VecLen(const RE::NiPoint3& v) noexcept
    {
        return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    }

    inline RE::NiPoint3 NormalizeVec(const RE::NiPoint3& v) noexcept
    {
        const float len = VecLen(v);
        return (len > 1e-4f) ? RE::NiPoint3{ v.x / len, v.y / len, v.z / len } : RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
    }

    inline RE::NiPoint3 RotateYaw(const RE::NiPoint3& dir, float yawRad) noexcept
    {
        const float c = std::cos(yawRad);
        const float s = std::sin(yawRad);
        return NormalizeVec(RE::NiPoint3{
            dir.x * c + dir.y * s,
            -dir.x * s + dir.y * c,
            dir.z
        });
    }

    inline RE::NiPoint3 ActorAimCenter(RE::Actor* actor) noexcept
    {
        if (!actor) return {};
        auto pos = actor->GetPosition();
        const auto lo = actor->GetBoundMin();
        const auto hi = actor->GetBoundMax();
        pos.z += std::max(28.0f, (lo.z + hi.z) * 0.5f);
        return pos;
    }

    // 점에서 액터의 몸통 상자까지의 수평 거리. 상자 안이면 0이다.
    inline float DistanceToBody(const RE::NiPoint3& point, RE::Actor* actor) noexcept
    {
        const float yaw = actor->GetAngleZ();
        const float c = std::cos(yaw), s = std::sin(yaw);
        const auto away = point - actor->GetPosition();
        const float x = c * away.x - s * away.y, y = s * away.x + c * away.y;
        const float scale = actor->GetBaseHeight();
        const auto lo = actor->GetBoundMin() * scale;
        const auto hi = actor->GetBoundMax() * scale;
        return std::hypot(x - std::max(lo.x, std::min(x, hi.x)), y - std::max(lo.y, std::min(y, hi.y)));
    }

    // 착지 검사는 제 몸에서 이만큼 떨어진 자리부터 받는다. 더 짧은 이동은 하지 않는다.
    inline constexpr float kShortestDash = Core::kTotemRadius + 24.0f;

    // 적의 앞에 설 때까지 갈 거리. 96은 보통 몸의 기준이다. 몸이 크면 착지 검사가 액터와 벌려 두게 하는 간격만큼 덜 간다.
    inline float ApproachDistance(const RE::NiPoint3& from, RE::Actor* target, float distance) noexcept
    {
        return std::min(distance - 96.0f, DistanceToBody(from, target) - (Core::kTotemRadius + 8.0f));
    }

    // 액터의 몸을 세운 원기둥. 팔을 벌린 폭까지 재는 경계 상자는 반폭을 60으로 묶어 옆을 지나간 것을 맞은 것으로 치지 않는다.
    inline Core::ReachBody BodyCylinder(RE::Actor* actor) noexcept
    {
        const float scale = actor->GetBaseHeight();
        const auto lo = actor->GetBoundMin() * scale;
        const auto hi = actor->GetBoundMax() * scale;
        const auto feet = actor->GetPosition();
        return { { feet.x, feet.y, feet.z }, std::clamp((hi.x - lo.x + hi.y - lo.y) * 0.25f, 15.0f, 60.0f),
            std::max(40.0f, actor->GetHeight()) };
    }

    // 몸통 원기둥과, 그 밖으로 뻗은 팔다리의 관절. 무기의 충돌체가 닿는 곳을 이것으로 본다.
    inline std::vector<Core::ReachBody> BodyParts(RE::Actor* actor)
    {
        constexpr double kLimbRadius = 12.0;
        std::vector<Core::ReachBody> parts{ BodyCylinder(actor) };
        RE::BSVisit::TraverseScenegraphCollision(actor->Get3D(false), [&](RE::bhkNiCollisionObject* collision) {
            const auto* bone = collision->sceneObject;
            if (bone && bone->GetCollisionLayer() == RE::COL_LAYER::kBiped) {
                const auto& at = bone->world.translate;
                parts.push_back({ { at.x, at.y, at.z - kLimbRadius }, kLimbRadius, kLimbRadius * 2.0 });
            }
            return RE::BSVisit::BSVisitControl::kContinue;
        });
        return parts;
    }

    // 세대 1 재발사 거리: 맞은 액터의 앞면에서 뒷면을 막 지난 곳. 반폭을 60으로 묶어, 일렬로 선 다음 적
    // 안쪽(충돌이 잡히지 않는 곳)에서 다시 나가지 않게 한다. 더 큰 액터는 이미 맞힌 적 통과가 한 번 더 민다.
    inline float Gen1PassClearance(RE::Actor* actor) noexcept
    {
        if (!actor) return 60.0f;
        const auto lo = actor->GetBoundMin();
        const auto hi = actor->GetBoundMax();
        const float halfWidth = std::clamp(std::max(hi.x - lo.x, hi.y - lo.y) * 0.5f, 15.0f, 60.0f);
        return halfWidth * 2.0f + 10.0f;
    }
}
