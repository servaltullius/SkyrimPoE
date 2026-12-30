#include "PCH.h"
#include "runtime/SkillMotion.h"

#include "core/CycloneSpin.h"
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

        // 보이는 몸 전체를 옮기고 돌리는 노드. 동작 클립은 그 아래의 뼈만 쓴다.
        class Body
        {
        public:
            void Set(Player& player, const Point& offset, float angle)
            {
                auto* node = Find(player);
                if (!node) return;
                if (node != node_) {
                    node_ = node;
                    base_ = node->local.translate;
                    turn_ = node->local.rotate;
                }
                const auto* parent = node->parent;
                const float scale = parent && parent->world.scale > 0.0f ? parent->world.scale : 1.0f;
                node->local.translate = base_ + (parent ? parent->world.rotate.Transpose() * offset : offset) / scale;
                const float c = std::cos(angle), s = std::sin(angle);
                RE::NiMatrix3 about;
                about.entry[0][0] = c;
                about.entry[0][1] = -s;
                about.entry[1][0] = s;
                about.entry[1][1] = c;
                node->local.rotate = about * turn_;
            }

            // 3D가 새로 만들어졌으면 되돌릴 것이 없다.
            void Restore(Player* player)
            {
                if (node_ && player && Find(*player) == node_) {
                    node_->local.translate = base_;
                    node_->local.rotate = turn_;
                }
                node_ = nullptr;
            }

            [[nodiscard]] bool Moved() const { return node_ != nullptr; }

        private:
            static RE::NiAVObject* Find(Player& player)
            {
                static const RE::BSFixedString kBody{ "NPC" };
                auto* root = player.Get3D(false);
                return root ? root->GetObjectByName(kBody) : nullptr;
            }

            RE::NiAVObject* node_ = nullptr;  // 견주는 데만 쓴다. 쓰기 전에 늘 다시 찾는다
            Point base_;
            RE::NiMatrix3 turn_;
        };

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
            bool burst{};
        };

        struct State
        {
            Core::MotionClock clock;
            std::optional<Path> path;
            double spinSeconds{}, spinElapsed{};
            int turns{};
            bool posed{};                  // 도는 동안 회오리바람의 자세가 아니라 제 클립을 보인다
            float hop{};                   // 도는 동안 몸이 뜨는 높이
            std::optional<float> heading;  // 몸이 바라볼 쪽(게임의 방위각). 연타가 적을 따라 돈다
            float facing{};                // 캐릭터가 보는 쪽에서 몸이 지금 돌아가 있는 각도
            Point trail;                   // 순간이동한 뒤 몸이 아직 따라오지 못한 거리
            double trailSeconds{}, trailElapsed{};
            double grace{};                // 연타가 엔진의 공격을 끊은 뒤 그 상태가 풀리기를 기다리는 시간
            Body body;
        };
        State g_state;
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
            g_state.posed = false;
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
            const auto share = static_cast<float>(Core::GlideShare(part, path.burst));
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
            g_state.posed = false;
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
        if (!Begin(player) || turns < 1) return;
        Start(player, motion, seconds, 0.0);
        if (g_state.clock.Motion() == Core::SkillMotion::None) return;
        g_state.turns = turns;
        g_state.posed = true;
        g_state.hop = peak;
    }

    void Drum(double seconds)
    {
        auto* player = Player::GetSingleton();
        if (Free(player, false, true) && !CycloneRuntime::HoldsBody())
            Start(player, Core::SkillMotion::Drum, seconds, Core::kDrumRaised);
    }

    void Strike(double interval, const Point& toward, bool cutAttack, Core::SkillMotion motion)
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
        g_state.posed = false;
        if (std::hypot(toward.x, toward.y) > 1.0f) g_state.heading = std::atan2(toward.x, toward.y);
        g_state.clock.Strike(interval, motion);
        if (g_state.clock.Motion() != motion) return;
        CycloneClip::Show(g_state.clock.Phase());
        if (!going) SetPose(player, motion);
    }

    void Whirl(double seconds, int turns)
    {
        auto* player = Player::GetSingleton();
        if (!Begin(player) || turns < 1 || !(seconds > 0.0) || !std::isfinite(seconds)) return;
        g_state.clock.Start(Core::SkillMotion::Whirl, seconds + Core::MotionClock::kFadeSec);  // 마지막 바퀴까지 다 돈 뒤에 자세를 푼다
        g_state.spinSeconds = seconds;
        g_state.spinElapsed = 0.0;
        g_state.turns = turns;
        g_state.posed = false;
        SetPose(player, Core::SkillMotion::Whirl);
    }

    void Glide(const Point& to, double seconds, float peak, bool burst)
    {
        auto* player = Player::GetSingleton();
        if (!player || !(seconds > 0.0) || !std::isfinite(seconds) || !std::isfinite(to.Length())) return;
        const auto here = player->GetPosition();
        g_state.path = Path{ here, to, here, Space(*player), seconds, 0.0, peak, burst };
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

    void Update(double dt)
    {
        auto* player = Player::GetSingleton();
        auto& s = g_state;
        if (g_reset.exchange(false)) {
            Cancel(player);
            // 동작 도중에 저장한 세이브에는 그 값이 남아 있다. 되돌리지 않으면 그 자세로 굳는다.
            const auto* values = player ? player->AsActorValueOwner() : nullptr;
            if (values && values->GetActorValue(kPoseValue) != 0.0f && !CycloneRuntime::HoldsBody())
                SetPose(player, Core::SkillMotion::None);
        }
        if (!player || !(dt > 0.0)) return;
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
            } else if (s.turns && !s.posed) {
                s.spinElapsed += dt;
            } else {
                CycloneClip::Show(s.clock.Phase());
            }
        }
        if (CycloneRuntime::HoldsBody()) return;

        Point offset;
        if (s.path) offset.z = Core::HopHeight(s.path->elapsed / s.path->seconds, s.path->peak);
        if (s.trailSeconds > 0.0) {
            s.trailElapsed += dt;
            const auto left = down ? 0.0 : 1.0 - Core::GlideShare(s.trailElapsed / s.trailSeconds, true);
            if (left > 0.0) offset += s.trail * static_cast<float>(left);
            else s.trailSeconds = 0.0;
        }
        const float wanted = s.heading ? WrapAngle(*s.heading - player->GetAngleZ()) : 0.0f;
        s.facing = WrapAngle(s.facing + WrapAngle(wanted - s.facing) * static_cast<float>(std::min(1.0, dt / 0.05)));
        if (down || (!s.heading && std::abs(s.facing) < 0.01f)) s.facing = 0.0f;
        double turned = 0.0;
        if (s.turns && s.posed) {
            const double share = Core::TurnOf(s.clock.Motion()).Share(s.clock.Phase());
            turned = share * s.turns * Core::CycloneSpin::kFullTurn;
            offset.z += Core::HopHeight(share, s.hop);
        } else if (s.turns) {
            turned = std::min(1.0, s.spinElapsed / s.spinSeconds) * s.turns * Core::CycloneSpin::kFullTurn;
            if (turned > 0.0) CycloneClip::Follow(turned);
        }
        // 방위각은 위에서 보아 시계 방향, 행렬의 각도는 반대 방향이다.
        const auto angle = static_cast<float>(turned) - s.facing;
        if (angle != 0.0f || offset.SqrLength() > 0.0f) s.body.Set(*player, offset, angle);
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
