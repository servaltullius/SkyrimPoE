#include "PCH.h"
#include "runtime/SlowMoment.h"

#include "core/SlowMoment.h"

namespace SkyrimPoE::Runtime::SlowMoment
{
    namespace
    {
        Core::SlowMoment g_moment;
        float g_written = 1.0f;  // 엔진에 마지막으로 쓴 배율
        std::atomic_bool g_reset{ false };

        bool Reads(float scale) { return std::abs(RE::BSTimer::QGlobalTimeMultiplier() - scale) < 1e-3f; }

        // 시간 감속 포효와 처형 장면은 정해진 길이가 있으므로 끝날 때까지 건드리지 않는다.
        // 처치나 막기에 시간을 잠깐 늦추는 다른 모드의 배율은 덮어쓴다. 그 모드도 끝나면 1배로 되돌린다.
        bool Reserved()
        {
            const auto* vats = RE::VATS::GetSingleton();
            if (vats && vats->mode != RE::VATS::VATS_MODE::kNone) return true;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* target = player ? player->AsMagicTarget() : nullptr;
            return target && target->HasEffectWithArchetype(RE::EffectArchetypes::ArchetypeID::kSlowTime);
        }

        void Write(float scale)
        {
            g_written = scale;
            if (RE::BSTimer::QGlobalTimeMultiplier() == scale) return;  // 비슷한 값에서 멈추면 1배로 돌아오지 못한다
            if (auto* timer = RE::BSTimer::GetSingleton()) timer->SetGlobalTimeMultiplier(scale, true);
        }

        // 다른 모드가 1.5초 넘게 유지한 배율은 잠깐 늦춘 것이 아니다. 우리 장면이 끝나면 그 배율로 돌아간다.
        struct Usual { float scale = 1.0f; double held = 0.0; } g_usual;
        void Watch(double dt)
        {
            const float now = RE::BSTimer::QGlobalTimeMultiplier();
            if (std::abs(now - g_usual.scale) < 1e-3f) g_usual.held += dt;
            else g_usual = { now, 0.0 };
        }

        void Drop()
        {
            const bool ours = g_moment.Active() && Reads(g_written);
            g_moment.Drop();
            if (ours) Write(g_moment.Rest());
            g_written = 1.0f;
        }
    }

    void Start(float scale, double seconds)
    {
        if (!g_reset.load() && !Reserved()) g_moment.Start(scale, seconds, RE::BSTimer::QGlobalTimeMultiplier(),
            g_moment.Active() ? g_moment.Rest() : g_usual.held > 1.5 ? g_usual.scale : 1.0f);
    }

    void Stop() { g_moment.Stop(); }

    double Update(double dt, bool paused)
    {
        if (g_reset.exchange(false)) Drop();
        const float past = g_written;  // 지난 갱신부터 지금까지는 이 배율로 흘렀다
        if (g_moment.Active() && !paused) {
            if (!Reserved()) Write(g_moment.Advance(dt));
            else g_moment.Drop();
            if (!g_moment.Active()) g_written = 1.0f;
        } else if (!paused) Watch(dt);
        return dt * past;
    }

    void Reset() { g_reset.store(true); }
}
