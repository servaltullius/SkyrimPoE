#include "PCH.h"
#include "runtime/CompanionActors.h"

#include "core/BuffShow.h"
#include "runtime/ModelEffects.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_map>

namespace SkyrimPoE::Runtime::CompanionActors
{
    namespace
    {
        using Point = RE::NiPoint3;

        constexpr double kLeaseSec = 0.4;    // Hold가 멈춘 뒤 서 있는 시간
        constexpr double kLoadSec = 3.0;     // 이만큼 기다려도 몸이 보이지 않으면 모형을 그린다
        constexpr double kRetrySec = 2.0;    // 세우지 못했을 때 다시 해 보는 간격
        constexpr float kFollow = 14.0f;     // 규칙이 옮긴 자리를 따라가는 빠르기(1/초)
        constexpr float kTurn = 9.0f;        // 몸을 돌리는 빠르기(1/초)
        constexpr float kWarp = 420.0f;      // 이보다 멀면 걸어가지 않고 그 자리에 나타난다
        constexpr float kWalkOn = 24.0f;     // 걷기 시작하는 빠르기. 멈추는 빠르기와 달라야 발이 떨리지 않는다
        constexpr float kWalkOff = 9.0f;
        constexpr float kLeapRise = 62.0f;
        // 규칙은 자리를 한 번에 옮기기도 한다. 몸은 이보다 빨리 미끄러지지 않는다.
        constexpr float kMagePace = 260.0f;
        constexpr float kWolfPace = 900.0f;
        constexpr std::uint64_t kHandSpark = 1ull << 59;  // Owner::Retinue 안에서 손의 번개가 쓰는 자리
        constexpr std::size_t kMaxPending = 512;

        // 드로거 행동의 왼손 시전. 준비가 끝나기 전에 보낸 신호는 버려지므로 받아들일 때까지 다시 보낸다.
        enum class Hex { None, Raise, Ready, Release };
        constexpr double kReadyAfter = 0.10;
        constexpr double kReleaseAfter = 0.20;
        constexpr double kGiveUpAfter = 0.70;

        struct Row
        {
            Stance stance{};
            RE::FormID actor{};
            double lease{};
            double waited{};    // 몸이 보이기를 기다린 시간
            double retryAt{};
            bool shown{};       // 3D가 뜬 뒤 한 번 자리를 잡았다
            bool down{};
            bool moving{};
            Point at{};
            float heading{};
            float speed{};
            Hex hex{};
            double hexTime{}, releaseAt{};
            double leapTime{}, leapFor{};
            Point leapFrom{};
        };

        std::unordered_map<std::uint64_t, Row>& Rows()
        {
            static auto& rows = *new std::unordered_map<std::uint64_t, Row>;
            return rows;
        }
        double g_now{};
        std::atomic_bool g_forget{};  // 불러오기는 다른 스레드에서 올 수 있어 표시만 남긴다

        void ForgetIfAsked()
        {
            if (!g_forget.exchange(false)) return;
            // 옛 번호는 다른 액터일 수 있다. 저장에 남은 몸은 TotemWorld가 치운다.
            Rows().clear();
            g_now = 0;
        }

        float Heading(const Point& facing, float fallback)
        {
            return facing.x * facing.x + facing.y * facing.y > 1e-6f ? std::atan2(facing.x, facing.y) : fallback;
        }

        float Wrapped(float angle)
        {
            return std::remainder(angle, 2.0f * std::numbers::pi_v<float>);
        }

        void Dismiss(Row& row)
        {
            if (row.actor) TotemWorld::RetireById(std::exchange(row.actor, 0u));
            row.shown = row.down = row.moving = false;
            row.hex = Hex::None;
            row.leapFor = row.waited = 0;
        }

        bool Stand(Row& row)
        {
            if (row.actor) return true;
            if (g_now < row.retryAt || TotemWorld::PendingCount() >= kMaxPending) return false;
            row.retryAt = g_now + kRetrySec;
            const auto actor = TotemWorld::Spawn(RE::PlayerCharacter::GetSingleton(), row.stance.at, row.stance.shape);
            if (!actor) return false;
            row.actor = actor->GetFormID();
            row.at = row.stance.at;
            row.heading = Heading(row.stance.facing, actor->GetAngleZ());
            return true;
        }

        // 세 단계를 차례로 보낸다. 무기를 넣은 자세에서는 첫 신호가 먹지 않아 싸울 자세부터 잡게 한다.
        void Conjure(Row& row, RE::Actor& actor, double dt)
        {
            if (row.hex == Hex::None) return;
            row.hexTime += dt;
            const auto send = [&](const char* event, Hex next) {
                if (actor.NotifyAnimationGraph(event)) row.hex = next;
            };
            switch (row.hex) {
            case Hex::Raise:
                send("MLh_SpellAimedStart", Hex::Ready);
                if (row.hex == Hex::Raise) (void)actor.NotifyAnimationGraph("WeapEquip");
                break;
            case Hex::Ready:
                if (row.hexTime >= kReadyAfter) send("MLh_SpellReady_Event", Hex::Release);
                break;
            case Hex::Release:
                if (row.hexTime >= row.releaseAt) send("MLh_SpellRelease_Event", Hex::None);
                break;
            case Hex::None: break;
            }
            if (row.hexTime > row.releaseAt + kGiveUpAfter) row.hex = Hex::None;
        }

        void Walk(Row& row, RE::Actor& actor, float speed)
        {
            const bool moving = row.moving ? speed > kWalkOff : speed > kWalkOn;
            if (moving != row.moving && actor.NotifyAnimationGraph(moving ? "moveStart" : "moveStop")) row.moving = moving;
            (void)actor.SetGraphVariableFloat("Speed", row.moving ? speed : 0.0f);
            (void)actor.SetGraphVariableFloat("Direction", 0.0f);
        }

        void Move(Row& row, RE::Actor& actor, float dt)
        {
            const auto before = row.at;
            const auto& goal = row.stance.at;
            auto place = goal;
            if (row.leapFor > 0) {
                row.leapTime += dt;
                const auto t = static_cast<float>(std::min(1.0, row.leapTime / row.leapFor));
                row.at = row.leapFrom + (goal - row.leapFrom) * t;
                place = row.at;
                place.z += 4 * t * (1 - t) * kLeapRise;
                if (t >= 1) row.leapFor = 0;
            } else {
                const auto gap = goal - row.at;
                const auto left = gap.Length();
                if (left > kWarp) row.at = goal;
                else if (left > 0.01f) {
                    const auto pace = row.stance.shape == Shape::Wolf ? kWolfPace : kMagePace;
                    row.at += gap / left * std::min(left * (1 - std::exp(-kFollow * dt)), pace * dt);
                }
                place = row.at;
            }
            // 옮겨 온 거리로 걸음을 정한다. 순간 이동과 도약은 걸음이 아니다.
            const auto step = row.at - before;
            const auto pace = row.leapFor > 0 || step.Length() > kWarp ? 0.0f : std::hypot(step.x, step.y) / dt;
            row.speed += (pace - row.speed) * (1 - std::exp(-10 * dt));
            Walk(row, actor, row.speed);

            // 걷는 동안에는 가는 쪽을, 멈추거나 주문을 외울 때는 규칙이 정한 쪽을 본다.
            const bool strolling = row.moving && row.hex == Hex::None;
            const auto turn = Wrapped(Heading(strolling ? step : row.stance.facing, row.heading) - row.heading);
            row.heading = Wrapped(row.heading + turn * (1 - std::exp(-kTurn * dt)));
            if (actor.GetPosition().GetDistance(place) > 0.5f) actor.SetPosition(place, true);
            if (std::abs(Wrapped(row.heading - actor.GetAngleZ())) > 0.01f) actor.SetHeading(row.heading);
        }

        // 몸이 처음 보이는 순간. 플레이어와 다른 몸이 부딪혀 막히지 않게 한다.
        void Appear(Row& row, RE::Actor& actor)
        {
            row.shown = true;
            row.at = row.stance.at;
            row.heading = Heading(row.stance.facing, row.heading);
            actor.SetPosition(row.at, true);
            actor.SetHeading(row.heading);
            // 플레이어의 화살과 조준선이 소환수에 막히지 않게 한다.
            if (auto* model = actor.Get3D()) model->SetCollisionLayer(RE::COL_LAYER::kNonCollidable);
            if (row.stance.shape == Shape::StormMage) {
                (void)actor.NotifyAnimationGraph("WeapEquip");
                ModelEffects::Play(ModelEffects::kBoltImpact, row.at, 0.6f, 0.45f);
            } else {
                ModelEffects::Play(ModelEffects::kWolfRise, row.at, 1.0f, Core::kWolfRiseSec);
            }
        }

        // 뼈가 바닥에 쌓이려면 충돌을 되돌려야 한다. 처치가 아니므로 죽음을 알리지 않는다.
        void Collapse(RE::Actor& actor)
        {
            if (actor.IsDead()) return;
            if (auto* model = actor.Get3D()) model->SetCollisionLayer(RE::COL_LAYER::kBiped);
            actor.KillImpl(nullptr, 0.0f, false, true);
        }

        RE::NiAVObject* HandNode(RE::Actor& actor)
        {
            return actor.GetNodeByName("NPC L Hand [LHnd]");
        }

        bool Drive(std::uint64_t id, Row& row, float dt)
        {
            const auto actor = TotemWorld::Rebind(row.actor, row.stance.shape);
            if (!actor) return false;
            if (row.stance.fallen) {
                if (!row.down && actor->Is3DLoaded()) {
                    row.down = true;
                    Collapse(*actor);
                }
                return true;
            }
            if (!TotemWorld::Maintain(actor.get(), actor->GetPosition())) return false;
            if (!actor->Is3DLoaded()) {
                row.waited += dt;
                return true;
            }
            row.waited = 0;
            if (auto* body = actor->GetCharController())
                body->flags.set(RE::CHARACTER_FLAGS::kNoCharacterCollisions, RE::CHARACTER_FLAGS::kNotPushable);
            if (!row.shown) Appear(row, *actor);
            Move(row, *actor, dt);
            Conjure(row, *actor, dt);
            if (const auto* hand = row.stance.shape == Shape::StormMage ? HandNode(*actor) : nullptr)
                ModelEffects::Hold(ModelEffects::Owner::Retinue, id | kHandSpark, ModelEffects::kStormSpark, hand->world.translate,
                    row.hex == Hex::None ? 0.28f : 0.6f);
            return true;
        }

        RE::NiPointer<RE::Actor> Acting(std::uint64_t id)
        {
            const auto it = Rows().find(id);
            if (it == Rows().end() || !it->second.shown || it->second.stance.fallen) return {};
            return TotemWorld::Rebind(it->second.actor, it->second.stance.shape);
        }
    }

    bool Hold(std::uint64_t id, const Stance& stance)
    {
        ForgetIfAsked();
        if (!TotemWorld::Base(stance.shape)) return false;
        auto& row = Rows()[id];
        const bool rises = row.stance.fallen && !stance.fallen;
        if (rises || row.stance.shape != stance.shape) {
            Dismiss(row);
            row.retryAt = 0;
        }
        // 쓰러진 자리의 뼈는 그대로 둔다. 서 있던 몸이 없으면 무너질 뼈도 없다.
        if (stance.fallen && !row.actor) return false;
        row.stance = stance;
        row.lease = kLeaseSec;
        return Stand(row) && row.waited < kLoadSec;
    }

    void Cast(std::uint64_t id, double releaseIn)
    {
        if (!Acting(id)) return;
        auto& row = Rows().at(id);
        row.hex = Hex::Raise;
        row.hexTime = 0;
        row.releaseAt = std::max(kReleaseAfter, releaseIn);
    }

    void Bite(std::uint64_t id)
    {
        if (const auto actor = Acting(id)) (void)actor->NotifyAnimationGraph("attackStart_Attack1");
    }

    void Leap(std::uint64_t id, double seconds)
    {
        const auto actor = Acting(id);
        if (!actor || !(seconds > 0)) return;
        auto& row = Rows().at(id);
        row.leapFrom = row.at;
        row.leapTime = 0;
        row.leapFor = seconds;
        (void)actor->NotifyAnimationGraph("attackStart_ForwardPower");
    }

    std::optional<Point> Hand(std::uint64_t id)
    {
        const auto actor = Acting(id);
        const auto* hand = actor ? HandNode(*actor) : nullptr;
        if (!hand) return {};
        return hand->world.translate;
    }

    void Update(double seconds, bool paused)
    {
        ForgetIfAsked();
        if (paused || !(seconds > 0 && std::isfinite(seconds))) return;
        g_now += seconds;
        const auto dt = static_cast<float>(std::min(seconds, 0.1));
        for (auto it = Rows().begin(); it != Rows().end();) {
            auto& row = it->second;
            row.lease -= seconds;
            if (row.lease <= 0) {
                Dismiss(row);
                it = Rows().erase(it);
                continue;
            }
            // 장소를 옮겼거나 엔진이 치운 몸은 새로 세운다.
            if (row.actor && !Drive(it->first, row, dt)) Dismiss(row);
            ++it;
        }
    }

    void Reset()
    {
        g_forget = true;
    }
}
