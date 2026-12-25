#include "PCH.h"
#include "runtime/CycloneClip.h"

#include "core/CycloneSpin.h"
#include "runtime/Addresses.h"

namespace SkyrimPoE::Runtime::CycloneClip
{
    namespace
    {
        // prototypes/03-cyclone-clip/gen_cyclone_loop.py가 첫 뼈의 주석으로 적는다. 다른 모드의 클립과 이름으로는 가릴 수 없다.
        // OAR이 클립을 갈아 끼워도 animationName은 원래 동작의 것이기 때문이다.
        constexpr auto kMark = "SkyrimPoE.CycloneTurn"sv;
        constexpr float kFree = -1.0f;

        std::atomic<float> g_turn{ kFree };  // 한 바퀴를 1로 본 몸의 각도
        std::atomic<std::uint64_t> g_followed{ 0 };

        [[nodiscard]] const RE::hkaAnimation* CyclonePose(const RE::hkbClipGenerator& clip)
        {
            const auto* animation = clip.binding ? clip.binding->animation.get() : nullptr;
            if (!animation || animation->annotationTracks.empty()) return nullptr;
            const auto& marks = animation->annotationTracks[0].annotations;
            const char* text = marks.empty() ? nullptr : marks[0].text.c_str();
            return text && kMark == text ? animation : nullptr;
        }

        // 동작 그래프는 다른 스레드에서도 갱신된다.
        struct UpdateHook
        {
            static void Thunk(RE::hkbClipGenerator* clip, const RE::hkbContext& context, float timestep)
            {
                original(clip, context, timestep);
                const float turn = g_turn.load(std::memory_order_relaxed);
                if (turn < 0.0f || !clip->animationControl) return;
                const auto* pose = CyclonePose(*clip);
                if (!pose) return;
                clip->localTime = turn * pose->duration;
                clip->animationControl->localTime = clip->localTime;
                g_followed.fetch_add(1, std::memory_order_relaxed);
            }
            static inline REL::Relocation<decltype(Thunk)> original;
        };
    }

    void Install()
    {
        REL::Relocation<std::uintptr_t> vtable{ RE::VTABLE_hkbClipGenerator[0] };
        UpdateHook::original = vtable.write_vfunc(Addresses::kClipGeneratorUpdateVtableSlot, UpdateHook::Thunk);
    }

    void Follow(double angle) noexcept
    {
        const double turns = angle / Core::CycloneSpin::kFullTurn;
        g_turn.store(static_cast<float>(turns - std::floor(turns)), std::memory_order_relaxed);
    }

    void Release() noexcept { g_turn.store(kFree, std::memory_order_relaxed); }

    std::uint64_t Followed() noexcept { return g_followed.load(std::memory_order_relaxed); }
}
