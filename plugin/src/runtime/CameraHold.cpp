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
            bool walking{};     // 적을 베기 전부터 이동 키를 누르고 있었다
            bool approached{};  // 다가섰다. 다가설 자리가 없으면 넓은 장면을 그대로 둔다
        };

        struct State
        {
            Core::CameraHold hold;
            Core::CameraStyle style{};
            Core::CameraPoint start{}, center{};  // 시작한 자리의 가슴과 지금 화면의 한가운데
            Core::CameraAim wide{}, aim{};  // 처음 세운 방향과 지금 방향
            float way{ 1.0f };              // 천천히 도는 쪽
            double age{};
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
                { -forward[0], -forward[1], -forward[2] }, wanted + kGap);
            return std::max(50.0f, reach - kGap);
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

        void Approach(Player& player, float wanted, double dt)
        {
            auto& s = g_state;
            const float room = Room(player, s.center, s.aim, wanted);
            s.distance = Core::EaseDistance(s.distance, room, dt, room < wanted - 1.0f);
        }

        // 캐릭터 둘레에 선 다른 몸들의 가슴. 바닥에 누운 몸은 화면을 가리지 않는다.
        std::vector<Core::CameraPoint> Standing(const Player& player, float height)
        {
            std::vector<Core::CameraPoint> out;
            const auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return out;
            for (const auto& handle : lists->highActorHandles) {
                const auto actor = handle.get();
                if (!actor || actor.get() == &player || !actor->Is3DLoaded()) continue;
                const auto at = ModelEffects::BodyCenter(*actor);
                constexpr float kLying = 45.0f;
                if (at.z > height - kLying && at.z < height + 160.0f) out.push_back({ at.x, at.y, at.z });
            }
            return out;
        }

        // 한가운데를 카메라 쪽으로 미리 옮겨, 카메라 가까이 선 적에게 뛰어도 발이 화면 안에 남게 한다. 뛸 때마다 카메라가 따라가면 어지럽다.
        Core::CameraPoint Lean(Player& player, const Core::CameraPoint& chest, Core::CameraAim aim, float distance, float halfHeight, std::span<const Point> foes)
        {
            constexpr float kPast = 160.0f;  // 적을 스쳐 지나 뒤에 서는 가장 먼 거리
            float closest = 0.0f;
            for (const auto& at : foes) closest = std::max(closest, Core::Nearer(chest, { at.x, at.y, at.z }, aim.yaw) + kPast);
            const float reach = Core::NearReach(distance, aim.pitch, halfHeight, ModelEffects::ChestHeight(player));
            const float wanted = std::min(closest - reach, 0.35f * distance);
            if (!(wanted > 1.0f)) return chest;
            const float shift = std::min(wanted, Room(player, chest, { aim.yaw, 0.0f }, wanted));
            return { chest[0] - std::sin(aim.yaw) * shift, chest[1] - std::cos(aim.yaw) * shift, chest[2] };
        }

        // 시작한 자리와 벨 적들이 모두 들어오게 한가운데와 거리를 정한다.
        void Settle(Player& player, float wanted, std::span<const Point> foes)
        {
            auto& s = g_state;
            s.distance = Room(player, s.start, s.aim, wanted);
            s.center = Lean(player, s.start, s.aim, s.distance, s.halfHeight, foes);
            s.distance = Room(player, s.center, s.aim, wanted);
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

    void Keep(Player& player, float radius, std::span<const Point> foes, double dt)
    {
        auto* camera = RE::PlayerCamera::GetSingleton();
        const auto* root = camera ? camera->cameraRoot.get() : nullptr;
        auto& s = g_state;
        const auto style = UserSettingsStore::Get()->flurryCamera;
        if (!root || !g_enabled || g_reset.load() || style == Core::CameraStyle::Follow) return;
        const auto chest = ChestOf(player);
        const bool starting = !s.hold.Active();
        // 1인칭과 3인칭의 시야각이 다른 구성이 있다. 3인칭으로 바뀐 뒤의 값을 알 때까지 다시 잰다.
        constexpr double kSwitchSec = 0.25;
        constexpr float kSame = 0.01f;
        const float seen = starting || (s.firstPerson && s.age < kSwitchSec) ? HalfHeight() : s.halfHeight;
        const bool resized = !starting && std::abs(seen - s.halfHeight) > kSame;
        if (starting || resized) s.halfHeight = seen;
        const float wanted = Core::HoldDistance(radius, s.halfHeight);
        if (starting) {
            const bool first = camera->IsInFirstPerson();
            if (!first && !camera->IsInThirdPerson()) return;
            Wrap();
            const auto live = PoseOf(*root);
            const auto aim = Core::AimOf(live.turn);
            s.style = style;
            s.wide = { aim.yaw, Core::HoldPitch(aim.pitch, wanted, [&](float pitch) { return Room(player, chest, { aim.yaw, pitch }, wanted); }) };
            const auto beside = [&](float way) { return Room(player, chest, { s.wide.yaw + way * Core::CameraDrift::kMost, s.wide.pitch }, wanted); };
            s.way = beside(1.0f) >= beside(-1.0f) ? 1.0f : -1.0f;  // 트인 쪽으로 돈다
            s.age = 0.0;
            s.closing.reset();
            s.aim = s.wide;
            s.start = chest;
            Settle(player, wanted, foes);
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
            if (resized) {
                Settle(player, wanted, foes);
                s.hold.Glide(Core::CameraHold::kInSec);
            }
            s.age += dt;
            const auto shot = Core::ShotAt(s.style, s.wide, s.way, s.age);
            s.aim = shot.aim;
            // 캐릭터가 화면을 벗어나려 할 때만 천천히 따라간다.
            const float leash = Core::Leash(s.center, chest, s.aim, s.distance, s.halfHeight, ModelEffects::ChestHeight(player));
            s.center = Core::FollowSlowly(s.center, chest, leash, dt);
            Approach(player, wanted * shot.distance, dt);
        }
        Place();
    }

    bool Finish(Player& player, const Point& toward, std::span<const Point> fallen)
    {
        auto& s = g_state;
        if (!s.hold.Active() || s.hold.Leaving() || s.style != Core::CameraStyle::Film) return false;
        const float facing = std::atan2(toward.x, toward.y), wanted = Core::CloseDistance(s.halfHeight);
        const auto chest = ChestOf(player);
        const auto bodies = Standing(player, chest[2]);
        constexpr float kTouch = 60.0f, kGraze = 100.0f;  // 이보다 가까이 지나면 머리나 어깨를 뚫고, 이만큼 떨어지면 스치지 않는다
        // 덜 돌고, 벽에 막히지 않고, 지나는 길이나 앞에 선 몸이 없고, 벤 적이 캐릭터 옆에 함께 보이는 자리를 고른다.
        struct View { Core::CameraAim aim; Core::CameraPoint center; float room, passing, cost; } best{ .cost = std::numeric_limits<float>::max() };
        for (const float aside : { Core::kCloseAside, 0.35f, 1.0f, 1.4f }) {
            for (const float side : { 1.0f, -1.0f }) {
                const auto aim = Core::CloseAim(s.aim, facing, side * aside);
                const auto center = fallen.empty() ? chest : Core::BetweenThem(chest, { fallen[0].x, fallen[0].y, fallen[0].z }, aim.yaw);
                const float room = Room(player, center, aim, wanted);
                const auto eye = EyeOf(center, aim, room);
                float missing = 0.0f, weight = 0.9f;  // 방금 벤 적이 가장 중요하다
                for (const auto& at : fallen) missing += std::exchange(weight, 0.4f) * Core::OutOfFrame(eye, aim.yaw, { at.x, at.y, at.z });
                float hidden = 0.0f, passing = kGraze;
                for (const auto& body : bodies) {
                    hidden += Core::InTheWay(eye, aim.yaw, room, body);
                    passing = std::min(passing, Core::Passing(s.hold.Shown(), { eye, Core::TurnOf(aim), room }, body));
                }
                const float cost = missing + 0.5f * std::abs(aim.yaw - s.aim.yaw) + 0.4f * std::abs(aside - Core::kCloseAside) +
                    1.5f * hidden + 6.0f * std::max(0.0f, 0.8f - room / wanted) + 4.0f * (1.0f - passing / kGraze) + (passing < kTouch ? 100.0f : 0.0f);
                if (cost < best.cost) best = { aim, center, room, passing, cost };
            }
        }
        s.closing = CloseUp{ .left = 2.5, .walking = Walks() };
        // 좁은 곳에서는 몸이 화면을 덮고, 길이 막힌 곳에서는 카메라가 몸을 뚫는다. 그때는 넓은 장면을 그대로 둔다.
        if (best.room >= 0.55f * wanted && best.passing >= kTouch) {
            s.closing->approached = true;
            s.center = best.center;
            s.aim = best.aim;
            s.distance = best.room;
            s.hold.Glide(Core::CameraHold::kCloseSec);
        }
        SlowMoment::Start(0.28f, 0.34);
        return true;
    }

    void FinalBeat()
    {
        if (!g_state.closing) return;
        g_state.closing->left = 0.95;
        SlowMoment::Start(0.32f, 0.26);
    }

    // 다가선 장면을 끝내고 천천히 물러난다. 화면 표시는 카메라가 다 돌아온 뒤에 돌아온다.
    static void LetGo()
    {
        auto& s = g_state;
        if (!std::exchange(s.closing, std::nullopt)) return;
        SlowMoment::Stop();
        s.hold.Release(0.70);
    }

    void Release()
    {
        LetGo();
        HideDisplay(false);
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
        if (Taken(*player, *s.closing)) return Release();
        if (s.closing->left <= 0.0) return LetGo();
        if (s.closing->approached) {
            s.center = Core::FollowSlowly(s.center, ChestOf(*player), Core::kCloseShift + 15.0f, dt);
            // 다가선 뒤에도 조금씩 더 다가간다.
            const float closer = Core::CloseDistance(s.halfHeight) * (1.0f - 0.12f * static_cast<float>(std::min(1.0, s.closing->age / 2.0)));
            Approach(*player, closer, dt);
        }
        Place();
    }

    void Update(double dt, bool paused)
    {
        if (!paused) Advance(dt);
        const bool closing = g_state.closing.has_value() || (g_hidden.load() && g_state.hold.Leaving());
        HideDisplay(closing && !g_reset.load() && !MenuTakes());
    }

    // 불러오기 콜백에서도 부른다. 감춘 화면 표시는 다음 갱신이 돌려준다.
    void Reset() { g_reset.store(true); }


    bool Active() { return g_state.hold.Active(); }
    bool Settled() { return g_state.hold.Settled(); }
    float Distance() { return g_state.distance; }
    bool Closing() { return g_state.closing.has_value(); }
}
