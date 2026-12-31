#include "PCH.h"
#include "runtime/CameraHold.h"

#include "core/CameraHold.h"
#include "runtime/ModelEffects.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SlowMoment.h"
#include "runtime/UserSettingsStore.h"

namespace SkyrimPoE::Runtime::CameraHold
{
    namespace
    {
        using Player = RE::PlayerCharacter;
        using Point = RE::NiPoint3;

        // 마지막 적을 벤 뒤 다가선 장면
        struct CloseUp
        {
            double left{}, age{};
            bool walking{};  // 적을 베기 전부터 이동 키를 누르고 있었다
        };

        struct State
        {
            Core::CameraHold hold;
            Core::CameraStyle style{};
            Core::CameraPoint center{};
            Core::CameraAim wide{}, aim{};  // 처음 세운 방향과 지금 방향
            float way{ 1.0f };              // 천천히 도는 쪽
            double age{};
            unsigned shot{};
            std::optional<CloseUp> closing;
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
        std::optional<Core::CameraStyle> g_styleForTest;

        Core::CameraStyle Style() { return g_styleForTest.value_or(UserSettingsStore::Get()->flurryCamera); }

        const void* Space(const Player& player)
        {
            const auto* cell = player.GetParentCell();
            return cell && cell->IsInteriorCell() ? static_cast<const void*>(cell) : player.GetWorldspace();
        }

        Core::CameraPose PoseOf(const RE::NiAVObject& node)
        {
            const RE::NiQuaternion turn{ node.local.rotate };
            const auto& at = node.local.translate;
            Core::CameraPose pose{ { at.x, at.y, at.z }, { turn.w, turn.x, turn.y, turn.z } };
            if (const auto* player = Player::GetSingleton()) {
                const auto body = player->GetPosition();
                const auto forward = Core::SightOf(pose.turn);
                pose.reach = std::max(0.0f, (body.x - at.x) * forward[0] + (body.y - at.y) * forward[1] +
                    (body.z + ModelEffects::ChestHeight(*player) - at.z) * forward[2]);
            }
            return pose;
        }

        // 다른 모드가 시야각을 바꾸므로 설정값이 아니라 화면을 그리는 카메라에서 읽는다.
        float HalfHeight()
        {
            const auto* eye = RE::Main::WorldRootCamera();
            if (!eye) return Core::kUsualHalfHeight;
            const auto& view = eye->GetRuntimeData2().viewFrustum;
            return (view.fTop - view.fBottom) / 2;
        }

        // 벽에 닿지 않고 물러날 수 있는 거리. 날아가는 무기나 잘린 머리에는 막히지 않는다.
        float Room(Player& player, const Core::CameraPoint& center, Core::CameraAim aim, float wanted)
        {
            constexpr float kGap = 25.0f;  // 카메라가 벽 속을 비추지 않을 만큼 띄운다
            const auto* cell = player.GetParentCell();
            if (!cell || !cell->GetbhkWorld()) return wanted;
            const auto forward = Core::ForwardOf(aim);
            const float reach = ProjectileRuntime::WallDistance(&player, { center[0], center[1], center[2] },
                { -forward[0], -forward[1], -forward[2] }, wanted + kGap, true);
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

        Core::CameraPoint ChestOf(const Player& player)
        {
            const auto at = player.GetPosition();
            return { at.x, at.y, at.z + ModelEffects::ChestHeight(player) };
        }

        Core::CameraPoint EyeOf(const Core::CameraPoint& center, Core::CameraAim aim, float distance)
        {
            const auto forward = Core::ForwardOf(aim);
            return { center[0] - forward[0] * distance, center[1] - forward[1] * distance, center[2] - forward[2] * distance };
        }

        // 지금 정한 방향과 거리로 카메라를 둔다.
        void Place()
        {
            auto& s = g_state;
            s.hold.Keep({ EyeOf(s.center, s.aim, s.distance), Core::TurnOf(s.aim), s.distance });
        }

        // 그 자리에서 볼 때 다른 몸들이 캐릭터를 가리는 정도
        float Blocked(const Player& player, const Core::CameraPoint& center, Core::CameraAim aim, float distance)
        {
            const auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return 0.0f;
            const auto eye = EyeOf(center, aim, distance);
            float sum = 0.0f;
            for (const auto& handle : lists->highActorHandles) {
                const auto actor = handle.get();
                if (!actor || actor.get() == &player || !actor->Is3DLoaded()) continue;
                const auto at = ModelEffects::BodyCenter(*actor);
                constexpr float kLying = 45.0f;  // 바닥에 누운 몸은 화면을 가리지 않는다
                if (at.z > center[2] - kLying && at.z < center[2] + 160.0f) sum += Core::InTheWay(eye, aim.yaw, distance, { at.x, at.y, at.z });
            }
            return sum;
        }

        // 다가선 동안에는 화면 표시를 감춘다. 다른 창이 열리면 바로 돌려준다.
        std::atomic_bool g_hidden{ false };
        void HideDisplay(bool hide)
        {
            auto* ui = RE::UI::GetSingleton();
            if (!ui || hide == g_hidden.load()) return;
            if (hide && !ui->IsShowingMenus()) return;  // 사용자가 이미 껐다
            g_hidden.store(hide);
            ui->ShowMenus(!hide);
        }

        bool MenuTakes()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && (ui->GameIsPaused() || ui->IsApplicationMenuOpen() || ui->IsItemMenuOpen() || ui->IsModalMenuOpen() ||
                ui->IsMenuOpen(RE::DialogueMenu::MENU_NAME));
        }

        bool Walks()
        {
            const auto* controls = RE::PlayerControls::GetSingleton();
            return controls && (controls->data.autoMove || controls->data.moveInputVec.Length() > 0.1f);
        }

        // 다가선 장면을 보이는 동안 플레이어가 움직이거나 다시 싸우기 시작했다.
        bool Taken(const Player& player, CloseUp& closing)
        {
            constexpr double kSwing = 0.30;  // 연타를 연 강공격의 상태가 풀릴 틈
            constexpr double kWalk = 0.90;   // 베기 전부터 누르던 이동 키는 검을 뿌릴 때까지 봐준다
            const bool walks = Walks();
            closing.walking = closing.walking && walks;
            if (walks && (!closing.walking || closing.age > kWalk)) return true;
            const auto* state = player.AsActorState();
            return !state || !state->IsWeaponDrawn() ||
                (closing.age > kSwing && (state->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone || player.IsBlocking()));
        }

        void Leave(RE::PlayerCamera* camera)
        {
            g_state.closing.reset();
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
        const auto style = Style();
        if (!root || !g_enabled || g_reset.load() || style == Core::CameraStyle::Follow) return;
        const auto chest = ChestOf(player);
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
            s.style = style;
            s.wide = { aim.yaw, Core::HoldPitch(aim.pitch, wanted, [&](float pitch) { return Room(player, chest, { aim.yaw, pitch }, wanted); }) };
            const auto beside = [&](float way) { return Room(player, chest, { s.wide.yaw + way * Core::CameraDrift::kMost, s.wide.pitch }, wanted); };
            s.way = beside(1.0f) >= beside(-1.0f) ? 1.0f : -1.0f;  // 트인 쪽으로 돈다
            s.age = 0.0;
            s.shot = 0;
            s.closing.reset();
            s.aim = s.wide;
            s.distance = Room(player, chest, s.aim, wanted);
            s.space = Space(player);
            s.firstPerson = first;
            s.seconds = s.unseen = 0.0;
            s.hold.Start(live);
            if (first) camera->ForceThirdPerson();
        } else {
            if (std::exchange(s.closing, std::nullopt)) {  // 다가선 장면을 보이는 동안 다시 연타를 시작했다
                SlowMoment::Stop();
                s.hold.Glide(Core::CameraHold::kInSec);
            }
            s.age += dt;
            const auto shot = Core::ShotAt(s.style, s.wide, s.way, s.age);
            const bool cut = std::exchange(s.shot, shot.index) != shot.index;
            s.aim = shot.aim;
            // 카메라 쪽으로 다가온 캐릭터의 발이 화면 아래로 잘리지 않을 만큼만 놓아둔다.
            s.center = cut ? chest : Core::FollowSlowly(s.center, chest, 0.36f * s.distance, dt);
            const float room = Room(player, s.center, s.aim, wanted * shot.distance);
            s.distance = cut ? room : Core::EaseDistance(s.distance, room, dt);
            if (cut) s.hold.Glide(0.0);
        }
        Place();
    }

    bool Finish(Player& player, const Point& toward, std::span<const Point> fallen)
    {
        auto& s = g_state;
        const bool cut = s.style == Core::CameraStyle::Cuts;
        if (!s.hold.Active() || s.hold.Leaving() || (!cut && s.style != Core::CameraStyle::Film)) return false;
        const float facing = std::atan2(toward.x, toward.y), wanted = Core::CloseDistance(s.halfHeight);
        const auto chest = ChestOf(player);
        // 덜 돌고, 벽에 막히지 않고, 다른 몸이 앞을 가리지 않고, 벤 적이 캐릭터 옆에 함께 보이는 자리를 고른다.
        struct View { Core::CameraAim aim; Core::CameraPoint center; float room, cost; } best{ .cost = std::numeric_limits<float>::max() };
        for (const float aside : { Core::kCloseAside, 0.35f, 1.0f, 1.4f }) {
            for (const float side : { 1.0f, -1.0f }) {
                const auto aim = Core::CloseAim(s.aim, facing, side * aside, cut ? std::numbers::pi_v<float> : Core::kCloseTurnMost);
                const auto center = fallen.empty() ? chest : Core::BetweenThem(chest, { fallen[0].x, fallen[0].y, fallen[0].z }, aim.yaw);
                const float room = Room(player, center, aim, wanted);
                const auto eye = EyeOf(center, aim, room);
                float missing = 0.0f, weight = 0.9f;  // 방금 벤 적이 가장 중요하다
                for (const auto& at : fallen) missing += std::exchange(weight, 0.4f) * Core::OutOfFrame(eye, aim.yaw, { at.x, at.y, at.z });
                const float cost = missing + (cut ? 0.2f : 0.5f) * std::abs(aim.yaw - s.aim.yaw) + 0.4f * std::abs(aside - Core::kCloseAside) +
                    1.5f * Blocked(player, center, aim, room) + 6.0f * std::max(0.0f, 0.8f - room / wanted);
                if (cost < best.cost) best = { aim, center, room, cost };
            }
        }
        s.closing = CloseUp{ .left = 2.5, .walking = Walks() };
        // 좁은 곳에서는 몸이 화면을 덮으므로 넓은 장면을 그대로 둔다.
        if (best.room >= 0.55f * wanted) {
            s.center = best.center;
            s.aim = best.aim;
            s.distance = best.room;
            s.hold.Glide(cut ? 0.0 : Core::CameraHold::kCloseSec);
        }
        SlowMoment::Start(0.28f, 0.34);
        return true;
    }

    void FinalBeat()
    {
        if (!g_state.closing) return;
        // 끊어 돌아오는 방식은 적이 공중에 떠 있는 동안 끊지 않게 더 머문다.
        g_state.closing->left = g_state.style == Core::CameraStyle::Cuts ? 1.20 : 0.95;
        SlowMoment::Start(0.32f, 0.26);
    }

    void Release()
    {
        auto& s = g_state;
        if (!std::exchange(s.closing, std::nullopt)) return;
        SlowMoment::Stop();
        // 끊어 바꾸는 방식은 돌아올 때도 끊는다. 앞에서 등 뒤까지 돌아가면 어지럽다.
        if (s.style == Core::CameraStyle::Cuts) Leave(RE::PlayerCamera::GetSingleton());
        else s.hold.Release(0.70);
    }

    std::optional<float> Heading() { return g_state.hold.Active() ? std::optional{ g_state.aim.yaw } : std::nullopt; }

    static void Advance(double dt)
    {
        auto& s = g_state;
        auto* camera = RE::PlayerCamera::GetSingleton();
        if (g_reset.exchange(false)) {
            s.hold.Drop();
            s.closing.reset();
            s.firstPerson = false;
        }
        if (!s.hold.Active()) return;
        s.seconds += dt;
        s.unseen += dt;
        auto* player = Player::GetSingleton();
        // 문을 지났거나, 사용자가 시점을 바꿨거나, 처형 장면으로 넘어갔으면 붙들지 않는다.
        const bool lost = !player || !player->Is3DLoaded() || Space(*player) != s.space || s.unseen > 0.25;
        // 1인칭으로 돌아갈 때 카메라를 머릿속으로 날려 보내면 더 어지럽다. 바로 바꾼다.
        if (lost || (s.firstPerson && s.hold.Leaving())) {
            if (s.closing) SlowMoment::Stop();
            Leave(camera);
            return;
        }
        if (!s.closing) return;
        s.closing->age += dt;
        s.closing->left -= dt;
        if (s.closing->left <= 0.0 || Taken(*player, *s.closing)) {
            Release();
            return;
        }
        s.center = Core::FollowSlowly(s.center, ChestOf(*player), Core::kCloseShift + 15.0f, dt);
        // 다가선 뒤에도 조금씩 더 다가간다.
        const float closer = Core::CloseDistance(s.halfHeight) * (1.0f - 0.12f * static_cast<float>(std::min(1.0, s.closing->age / 2.0)));
        s.distance = Core::EaseDistance(s.distance, Room(*player, s.center, s.aim, closer), dt);
        Place();
    }

    void Update(double dt, bool paused)
    {
        if (!paused) Advance(dt);
        HideDisplay(g_state.closing.has_value() && !g_reset.load() && !MenuTakes());
    }

    void Reset()
    {
        g_reset.store(true);
        HideDisplay(false);
    }


    bool Active() { return g_state.hold.Active(); }
    bool Settled() { return g_state.hold.Settled(); }
    float Distance() { return g_state.distance; }
    bool Closing() { return g_state.closing.has_value(); }
    void SetStyleForTest(std::optional<Core::CameraStyle> style) { g_styleForTest = style; }
}
