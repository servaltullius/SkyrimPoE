#include "PCH.h"
#include "runtime/CameraHold.h"

#include "core/CameraHold.h"
#include "runtime/ModelEffects.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/UserSettingsStore.h"

namespace SkyrimPoE::Runtime::CameraHold
{
    namespace
    {
        using Player = RE::PlayerCharacter;
        using Point = RE::NiPoint3;

        struct State
        {
            Core::CameraHold hold;
            Core::CameraPoint center{};
            Core::CameraAim aim{};
            float distance{};
            float halfHeight{};     // 시작할 때의 시야. 도중에 시야각이 바뀌어도 앞뒤로 움직이지 않게 그대로 쓴다
            const void* space{};
            bool firstPerson{};     // 1인칭에서 시작했다. 몸이 보여야 하므로 3인칭으로 바꾸고 끝나면 되돌린다
            double seconds{};       // 카메라가 아직 쓰지 않은 시간
            double unseen{};        // 3인칭 카메라가 불리지 않은 시간
        };
        State g_state;
        bool g_enabled{};
        std::atomic_bool g_reset{ false };

        const void* Space(const Player& player)
        {
            const auto* cell = player.GetParentCell();
            return cell && cell->IsInteriorCell() ? static_cast<const void*>(cell) : player.GetWorldspace();
        }

        Core::CameraPose PoseOf(const RE::NiAVObject& node)
        {
            const RE::NiQuaternion turn{ node.local.rotate };
            const auto& at = node.local.translate;
            return { { at.x, at.y, at.z }, { turn.w, turn.x, turn.y, turn.z } };
        }

        // 다른 모드가 시야각을 바꾸므로 설정값이 아니라 화면을 그리는 카메라에서 읽는다.
        float HalfHeight()
        {
            const auto* eye = RE::Main::WorldRootCamera();
            if (!eye) return Core::kUsualHalfHeight;
            const auto& view = eye->GetRuntimeData2().viewFrustum;
            return (view.fTop - view.fBottom) / 2;
        }

        // 벽에 닿지 않고 물러날 수 있는 거리
        float Room(Player& player, const Core::CameraPoint& center, Core::CameraAim aim, float wanted)
        {
            constexpr float kGap = 25.0f;  // 카메라가 벽 속을 비추지 않을 만큼 띄운다
            const auto* cell = player.GetParentCell();
            if (!cell || !cell->GetbhkWorld()) return wanted;
            const auto forward = Core::ForwardOf(aim);
            const float reach = ProjectileRuntime::WallDistance(&player, { center[0], center[1], center[2] },
                { -forward[0], -forward[1], -forward[2] }, wanted + kGap);
            return std::max(80.0f, reach - kGap);
        }

        struct UpdateHook
        {
            static void Thunk(RE::ThirdPersonState* view, RE::BSTSmartPointer<RE::TESCameraState>& next)
            {
                original(view, next);
                auto& s = g_state;
                if (g_reset.load() || !s.hold.Active()) return;
                auto* camera = RE::PlayerCamera::GetSingleton();
                auto* root = camera ? camera->cameraRoot.get() : nullptr;
                if (!root || camera->currentState.get() != view) return;
                s.unseen = 0.0;
                const auto shown = s.hold.Advance(std::exchange(s.seconds, 0.0), PoseOf(*root));
                if (!shown) return;
                const RE::NiQuaternion turn{ shown->turn[0], shown->turn[1], shown->turn[2], shown->turn[3] };
                view->translation = { shown->at[0], shown->at[1], shown->at[2] };
                view->rotation = turn;
                root->local.translate = view->translation;
                turn.ToRotation(root->local.rotate);
                RE::NiUpdateData data{};
                root->Update(data);
            }
            static inline REL::Relocation<decltype(Thunk)> original;
        };

        // SmoothCam은 게임에 들어온 뒤에 같은 자리를 감싸고, 매번 마지막에 카메라의 자리를 다시 쓴다. 일찍 감싸면 우리가 놓은
        // 자리가 지워진다. 그래서 스킬을 처음 쓸 때 가장 바깥에서 감싼다. 그러면 받는 카메라도 그 모드가 정한 마지막 값이다.
        void Wrap()
        {
            static bool wrapped = false;
            if (std::exchange(wrapped, true)) return;
            REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_ThirdPersonState[0] };
            UpdateHook::original = *reinterpret_cast<std::uintptr_t*>(vtable.address() + 3 * sizeof(std::uintptr_t));
            vtable.write_vfunc(3, UpdateHook::Thunk);
            SKSE::log::info("CameraHold: wrapped the third-person camera update.");
        }

        void Leave(RE::PlayerCamera* camera)
        {
            g_state.hold.Drop();
            if (std::exchange(g_state.firstPerson, false) && camera && camera->IsInThirdPerson()) camera->ForceFirstPerson();
        }
    }

    void Enable() { g_enabled = true; }

    void Keep(Player& player, float radius, double dt)
    {
        auto* camera = RE::PlayerCamera::GetSingleton();
        const auto* root = camera ? camera->cameraRoot.get() : nullptr;
        auto& s = g_state;
        if (!root || !g_enabled || g_reset.load() || !UserSettingsStore::Get()->cameraHold) return;
        const auto at = player.GetPosition();
        const Core::CameraPoint chest{ at.x, at.y, at.z + ModelEffects::ChestHeight(player) };
        const bool starting = !s.hold.Active();
        if (starting) s.halfHeight = HalfHeight();
        const float wanted = Core::HoldDistance(radius, s.halfHeight);
        if (starting) {
            const bool first = camera->IsInFirstPerson();
            if (!first && !camera->IsInThirdPerson()) return;
            Wrap();
            const auto live = PoseOf(*root);
            const auto aim = Core::AimOf(live.turn);
            s.center = chest;
            s.aim = { aim.yaw, Core::HoldPitch(aim.pitch, wanted, [&](float pitch) { return Room(player, chest, { aim.yaw, pitch }, wanted); }) };
            s.distance = Room(player, chest, s.aim, wanted);
            s.space = Space(player);
            s.firstPerson = first;
            s.seconds = s.unseen = 0.0;
            s.hold.Start(live);
            if (first) camera->ForceThirdPerson();
        } else {
            s.center = Core::FollowSlowly(s.center, chest, 0.45f * s.distance, dt);
            const float room = Room(player, s.center, s.aim, wanted);
            s.distance += (room - s.distance) * static_cast<float>(std::min(1.0, dt / 0.25));
        }
        const auto forward = Core::ForwardOf(s.aim);
        s.hold.Keep({ { s.center[0] - forward[0] * s.distance, s.center[1] - forward[1] * s.distance, s.center[2] - forward[2] * s.distance },
            Core::TurnOf(s.aim) });
    }

    void Update(double dt)
    {
        auto& s = g_state;
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (g_reset.exchange(false)) {
            s.hold.Drop();
            s.firstPerson = false;
        }
        if (!s.hold.Active()) return;
        s.seconds += dt;
        s.unseen += dt;
        const auto* player = Player::GetSingleton();
        // 문을 지났거나, 사용자가 시점을 바꿨거나, 처형 장면으로 넘어갔으면 붙들지 않는다.
        const bool lost = !player || !player->Is3DLoaded() || Space(*player) != s.space || s.unseen > 0.25;
        // 1인칭으로 돌아갈 때 카메라를 머릿속으로 날려 보내면 더 어지럽다. 바로 바꾼다.
        if (lost || (s.firstPerson && s.hold.Leaving())) Leave(camera);
    }

    void Reset() { g_reset.store(true); }

    bool Active() { return g_state.hold.Active(); }
    bool Settled() { return g_state.hold.Settled(); }
    float Distance() { return g_state.distance; }
}
