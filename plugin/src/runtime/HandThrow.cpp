#include "PCH.h"
#include "runtime/HandThrow.h"

#include "core/ThrowArm.h"

namespace SkyrimPoE::Runtime::HandThrow
{
    namespace
    {
        std::array<Core::ThrowArm, 3> g_arms;

        // 손마다 시전 동작을 부르는 바닐라의 신호. 두 손 동작은 왼손의 그래프가 맡아서 당기고 내지르는 신호가 왼손과 같다.
        struct Cues
        {
            const char* start;
            const char* ready;
            const char* release;
        };
        constexpr std::array<Cues, 3> kCues{ {
            { "MRh_SpellAimedStart", "MRh_SpellReady_Event", "MRh_SpellRelease_Event" },
            { "MLh_SpellAimedStart", "MLh_SpellReady_Event", "MLh_SpellRelease_Event" },
            { "DualMagic_SpellAimedStart", "MLh_SpellReady_Event", "MLh_SpellRelease_Event" },
        } };

        // 3인칭의 그래프는 두 값의 차로 몸을 섞는다. 한 손만 켜면 온몸이 그 손의 동작을 따르고, 둘 다 켜거나 끄면 팔마다 제 손의 동작을 따른다.
        constexpr const char* kWantRight = "bWantCastRight";
        constexpr const char* kWantLeft = "bWantCastLeft";
        bool g_posed = false;

        void Want(RE::Actor& player, const char* name, bool want)
        {
            if (bool live = false; player.GetGraphVariableBool(name, live) && live != want) player.SetGraphVariableBool(name, want);
        }
    }

    void Follow(RE::Actor& player, Hand hand, double now, double next, std::uint32_t serial, bool winding)
    {
        const auto index = static_cast<std::size_t>(hand);
        const auto& cues = kCues[index];
        const auto* camera = RE::PlayerCamera::GetSingleton();
        const bool firstPerson = camera && camera->IsInFirstPerson();
        const auto signals = g_arms[index].Follow(now, next, serial, winding,
            firstPerson ? Core::ThrowArm::kFirstPersonReleaseBefore : Core::ThrowArm::kReleaseBefore);
        if (signals.raise) {
            const bool right = hand != Hand::Left, left = hand != Hand::Right;
            // 내지르는 동작이 끝나면 몸이 시전 상태에서 빠져나가므로 다시 들여보낸다.
            if (right) (void)player.NotifyAnimationGraph("BeginCastRight");
            if (left) (void)player.NotifyAnimationGraph("BeginCastLeft");
            // 3인칭의 오른손은 빈손 상태에서만 팔을 든다. 누르고 있는 주문의 자세를 먼저 푼다. 이 신호는 자세를 단번에 바꾸므로
            // 내지른 팔이 아직 나가 있으면 보내지 않는다. 그때는 그래프가 내지르는 동작에서 다음 준비로 스스로 이어 준다.
            if (signals.fromRest && right) (void)player.NotifyAnimationGraph("MRh_Equipped_Event");
            if (signals.fromRest && left) (void)player.NotifyAnimationGraph("MLh_Equipped_Event");
            (void)player.NotifyAnimationGraph(cues.start);
        }
        if (signals.draw) (void)player.NotifyAnimationGraph(cues.ready);
        if (signals.release) (void)player.NotifyAnimationGraph(cues.release);
    }

    void Drop(Hand hand) noexcept { g_arms[static_cast<std::size_t>(hand)].Drop(); }
    void LetGo(Hand hand) noexcept { g_arms[static_cast<std::size_t>(hand)].LetGo(); }

    void Pose(RE::Actor& player, double now, bool engineRight, bool engineLeft)
    {
        const auto moving = [now](Hand hand) { return g_arms[static_cast<std::size_t>(hand)].Moving(now); };
        const bool both = moving(Hand::Both), right = moving(Hand::Right), left = moving(Hand::Left);
        if (!both && !right && !left) {
            if (g_posed) Unpose(player);
            return;
        }
        g_posed = true;
        // 두 손을 모은 동작은 왼손의 그래프에 들어 있다.
        Want(player, kWantRight, !both && (right || engineRight));
        Want(player, kWantLeft, both || left || engineLeft);
    }

    void Unpose(RE::Actor& player)
    {
        if (!std::exchange(g_posed, false)) return;
        Want(player, kWantRight, false);
        Want(player, kWantLeft, false);
    }

    void Clear() noexcept
    {
        g_arms = {};
        g_posed = false;
    }
}
