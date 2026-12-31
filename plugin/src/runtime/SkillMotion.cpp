#include "PCH.h"
#include "runtime/SkillMotion.h"

#include "core/CycloneSpin.h"
#include "runtime/BodyNode.h"
#include "runtime/CycloneClip.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/HeadTracking.h"
#include "runtime/ProjectileRuntime.h"

namespace SkyrimPoE::Runtime::SkillMotion
{
    namespace
    {
        using Player = RE::PlayerCharacter;
        using Point = RE::NiPoint3;

        constexpr auto kPoseValue = RE::ActorValue::kVariable09;  // 회오리바람과 같은 값(CycloneRuntime의 kOarActorValue)
        constexpr float kStep = 42.0f;                            // 한 번에 오르내릴 수 있는 높이

        // 세계의 위쪽을 축으로 돌린다.
        RE::NiMatrix3 Turned(float angle)
        {
            const float c = std::cos(angle), s = std::sin(angle);
            RE::NiMatrix3 turn;
            turn.entry[0][0] = c;
            turn.entry[0][1] = -s;
            turn.entry[1][0] = s;
            turn.entry[1][1] = c;
            return turn;
        }

        // 문이나 다른 스킬이 플레이어를 옮기면 이어 가지 않는다.
        const void* Space(const Player& player)
        {
            const auto* cell = player.GetParentCell();
            return cell && cell->IsInteriorCell() ? static_cast<const void*>(cell) : player.GetWorldspace();
        }

        float WrapAngle(float angle)
        {
            return std::remainder(angle, 2.0f * std::numbers::pi_v<float>);
        }

        struct Path
        {
            Point from, to, last;
            const void* space{};
            double seconds{}, elapsed{};
            float peak{};
            Core::Pace pace{};
        };

        struct State
        {
            Core::MotionClock clock;
            std::optional<Path> path;
            int turns{};                   // 이 동작을 하는 동안 도는 바퀴 수
            float hop{};                   // 그동안 몸이 뜨는 높이
            std::optional<float> heading;  // 몸이 바라볼 쪽(게임의 방위각). 연타가 적을 따라 돈다
            float facing{};                // 캐릭터가 보는 쪽에서 몸이 지금 돌아가 있는 각도
            Point trail;                   // 순간이동한 뒤 몸이 아직 따라오지 못한 거리
            double trailSeconds{}, trailElapsed{};
            double grace{};                // 연타가 엔진의 공격을 끊은 뒤 그 상태가 풀리기를 기다리는 시간
            BodyNode body;
        };
        State g_state;
        struct Due { double wait{}; std::function<void()> act; };
        std::vector<Due> g_later;
        std::atomic_bool g_reset{ false };

        void SetPose(Player* player, Core::SkillMotion motion)
        {
            HeadTracking::Suppress(player, motion != Core::SkillMotion::None);
            if (motion == Core::SkillMotion::None) CycloneClip::Release();
            if (auto* values = player ? player->AsActorValueOwner() : nullptr)
                values->SetActorValue(kPoseValue, static_cast<float>(motion));
        }

        // 동작을 보일 수 있는 몸인가
        bool Free(Player* player, bool attacking = false, bool blocking = false)
        {
            const auto* state = player && player->Is3DLoaded() && !player->IsDead() ? player->AsActorState() : nullptr;
            return state && state->IsWeaponDrawn() && (attacking || state->GetAttackState() == RE::ATTACK_STATE_ENUM::kNone) &&
                state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal && state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal &&
                !state->IsBleedingOut() && !player->IsStaggering() && !player->IsInRagdollState() && !player->IsInKillMove() &&
                !player->IsOnMount() && player->IsBlocking() == blocking;
        }

        bool Begin(Player* player) { return Free(player) && !CycloneRuntime::HoldsBody(); }

        void EndPose(Player* player)
        {
            g_state.clock = {};
            g_state.turns = 0;
            g_state.hop = 0.0f;
            g_state.heading.reset();
            g_state.grace = 0.0;
            SetPose(player, Core::SkillMotion::None);
        }

        // 다음 자리까지 벽이 없고 바닥이 이어지면 옮긴다.
        bool Advance(Player& player, Path& path, double dt)
        {
            path.elapsed += dt;
            const double part = path.elapsed / path.seconds;
            const auto here = player.GetPosition();
            constexpr float kPushed = 150.0f;  // 한 갱신에 이보다 멀리 가 있으면 다른 것이 옮긴 것이다
            if (Space(player) != path.space || here.GetDistance(path.last) > kPushed) return false;
            const auto share = static_cast<float>(Core::GlideShare(part, path.pace));
            auto next = path.from + (path.to - path.from) * share;
            if (part < 1.0) {
                const float ground = ProjectileRuntime::GroundZ(&player, next);
                if (std::isfinite(ground) && std::abs(ground - next.z) <= kStep) next.z = ground + 2.0f;
            }
            const auto delta = next - here;
            const float distance = delta.Length();
            if (!std::isfinite(distance)) return false;
            if (distance > 1.0f) {
                const Point chest{ 0.0f, 0.0f, 65.0f };
                const auto* cell = player.GetParentCell();
                if (!cell || !cell->GetbhkWorld() ||
                    ProjectileRuntime::WallDistance(&player, here + chest, delta / distance, distance) < distance) return false;
                player.SetPosition(next, true);
            }
            path.last = player.GetPosition();
            return part < 1.0;
        }
    }

    namespace
    {
        void Start(Player* player, Core::SkillMotion motion, double seconds, double from)
        {
            g_state.turns = 0;
            g_state.hop = 0.0f;
            g_state.heading.reset();
            g_state.clock.Start(motion, seconds, from);
            if (g_state.clock.Motion() == Core::SkillMotion::None) return;
            CycloneClip::Show(g_state.clock.Phase());
            SetPose(player, motion);
        }
    }

    void Play(Core::SkillMotion motion, double seconds, double from)
    {
        auto* player = Player::GetSingleton();
        if (Begin(player)) Start(player, motion, seconds, from);
    }

    void Turn(Core::SkillMotion motion, double seconds, int turns, float peak)
    {
        auto* player = Player::GetSingleton();
        if (!Begin(player)) return;
        Start(player, motion, seconds, 0.0);
        if (g_state.clock.Motion() == Core::SkillMotion::None) return;
        g_state.turns = turns;
        g_state.hop = peak;
    }

    void Drum(double seconds)
    {
        auto* player = Player::GetSingleton();
        if (Free(player, false, true) && !CycloneRuntime::HoldsBody())
            Start(player, Core::SkillMotion::Drum, seconds, 0.0);
    }

    void Strike(double interval, const Point& toward, bool cutAttack, Core::SkillMotion motion, int step, bool last)
    {
        auto* player = Player::GetSingleton();
        if (!Free(player, true) || CycloneRuntime::HoldsBody()) return;
        if (player->AsActorState()->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) {
            if (!cutAttack) return;
            // 연타를 연 강공격의 남은 휘두르기를 끊고 연타의 동작을 잇는다.
            (void)player->NotifyAnimationGraph("attackStop");
            g_state.grace = 0.2;
        }
        const bool going = g_state.clock.Motion() == motion;
        g_state.turns = 0;
        g_state.hop = 0.0f;
        g_state.clock.Strike(interval, motion, step, last);
        if (g_state.clock.Motion() != motion) return;
        Face(toward);
        CycloneClip::Show(g_state.clock.Phase());
        if (!going) SetPose(player, motion);
    }

    void Face(const Point& toward, bool now)
    {
        if (g_state.clock.Motion() == Core::SkillMotion::None || !(std::hypot(toward.x, toward.y) > 0.01f)) return;
        g_state.heading = std::atan2(toward.x, toward.y);
        if (const auto* player = now ? Player::GetSingleton() : nullptr) g_state.facing = WrapAngle(*g_state.heading - player->GetAngleZ());
    }

    void Glide(const Point& to, double seconds, float peak, Core::Pace pace)
    {
        auto* player = Player::GetSingleton();
        if (!player || !(seconds > 0.0) || !std::isfinite(seconds) || !std::isfinite(to.Length())) return;
        const auto here = player->GetPosition();
        g_state.path = Path{ here, to, here, Space(*player), seconds, 0.0, peak, pace };
    }

    void Arrive()
    {
        auto* player = Player::GetSingleton();
        if (g_state.path && player) (void)Advance(*player, *g_state.path, g_state.path->seconds);
        g_state.path.reset();
    }

    bool Gliding() { return g_state.path.has_value(); }

    void Trail(const Point& from, double seconds)
    {
        auto* player = Player::GetSingleton();
        if (!player || !(seconds > 0.0) || !std::isfinite(from.Length()) || CycloneRuntime::HoldsBody()) return;
        g_state.trail = from - player->GetPosition();
        g_state.trailSeconds = seconds;
        g_state.trailElapsed = 0.0;
    }

    void Later(double seconds, std::function<void()> act)
    {
        if (act && std::isfinite(seconds)) g_later.push_back({ seconds, std::move(act) });
    }

    void Update(double dt)
    {
        auto* player = Player::GetSingleton();
        auto& s = g_state;
        if (g_reset.exchange(false)) {
            g_later.clear();
            Cancel(player);
            // 동작 도중에 저장한 세이브에는 그 값이 남아 있다. 되돌리지 않으면 그 자세로 굳는다.
            const auto* values = player ? player->AsActorValueOwner() : nullptr;
            if (values && values->GetActorValue(kPoseValue) != 0.0f && !CycloneRuntime::HoldsBody())
                SetPose(player, Core::SkillMotion::None);
        }
        if (!player || !(dt > 0.0)) return;
        std::vector<Due> due;  // 부른 것이 새로 맡길 수 있으니 목록에서 먼저 뺀다
        for (std::size_t i = 0; i < g_later.size();) {
            if ((g_later[i].wait -= dt) > 0.0) {
                ++i;
                continue;
            }
            due.push_back(std::move(g_later[i]));
            g_later.erase(g_later.begin() + static_cast<std::ptrdiff_t>(i));
        }
        for (const auto& entry : due) entry.act();
        const auto* state = player->AsActorState();
        const bool down = !player->Is3DLoaded() || player->IsDead() || !state || player->IsInRagdollState() ||
            state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal;
        if (s.path && (down || !Advance(*player, *s.path, dt))) s.path.reset();
        if (s.clock.Motion() != Core::SkillMotion::None) {
            s.grace -= dt;
            s.clock.Advance(dt);
            if (s.clock.Motion() == Core::SkillMotion::None ||
                !Free(player, s.grace > 0.0, s.clock.Motion() == Core::SkillMotion::Drum)) {
                EndPose(player);
            } else {
                CycloneClip::Show(s.clock.Phase());
            }
        }
        if (CycloneRuntime::HoldsBody()) return;

        Point offset;
        if (s.path) offset.z = Core::HopHeight(s.path->elapsed / s.path->seconds, s.path->peak);
        if (s.trailSeconds > 0.0) {
            s.trailElapsed += dt;
            const auto left = down ? 0.0 : 1.0 - Core::GlideShare(s.trailElapsed / s.trailSeconds, Core::Pace::Burst);
            if (left > 0.0) offset += s.trail * static_cast<float>(left);
            else s.trailSeconds = 0.0;
        }
        const float wanted = s.heading ? WrapAngle(*s.heading - player->GetAngleZ()) : 0.0f;
        s.facing = WrapAngle(s.facing + WrapAngle(wanted - s.facing) * static_cast<float>(std::min(1.0, dt / 0.05)));
        if (down || (!s.heading && std::abs(s.facing) < 0.01f)) s.facing = 0.0f;
        const double share = Core::TurnOf(s.clock.Motion()).Share(s.clock.Phase());
        const double turned = share * s.turns * Core::CycloneSpin::kFullTurn;
        offset.z += Core::HopHeight(share, s.hop);
        if (turned != 0.0) {
            // 내디딘 몸의 무게중심은 발밑의 원점보다 앞에 있다. 원점을 축으로 돌면 몸이 옆으로 크게 휘둘리므로 무게중심을 축으로 돈다.
            const auto lean = Turned(-s.facing) * s.body.Lean(*player);
            offset += lean - Turned(static_cast<float>(turned)) * lean;
        }
        // 방위각은 위에서 보아 시계 방향, 행렬의 각도는 반대 방향이다.
        const auto angle = static_cast<float>(turned) - s.facing;
        if (angle != 0.0f || offset.SqrLength() > 0.0f) s.body.Set(*player, offset, Turned(angle));
        else if (s.body.Moved()) s.body.Restore(player);
    }

    void Cancel(Player* player)
    {
        auto& s = g_state;
        if (s.clock.Motion() == Core::SkillMotion::None && !s.path && !s.body.Moved() && !(s.trailSeconds > 0.0)) return;
        s.path.reset();
        s.trailSeconds = 0.0;
        s.facing = 0.0f;
        if (s.clock.Motion() != Core::SkillMotion::None) EndPose(player);
        s.body.Restore(player);
    }

    void Reset() { g_reset.store(true); }
}
