#include "PCH.h"
#include "runtime/CameraShake.h"

#include "runtime/Addresses.h"

namespace SkyrimPoE::Runtime::CameraShake
{
    namespace
    {
        const Core::Config* g_config = nullptr;

        // 엔진에서 지금 이어지고 있는 흔들림. 용의 착지처럼 게임이 건 것도 들어 있다.
        Core::CameraShake Playing()
        {
            if (REL::Module::get().version() != Addresses::kSupportedAeVersion) return {};
            static const REL::Relocation<const float*> strength{ REL::ID(Addresses::kAeCameraShakeStrengthId) };
            static const REL::Relocation<const float*> secondsLeft{ REL::ID(Addresses::kAeCameraShakeSecondsLeftId) };
            return { *strength.get(), *secondsLeft.get() };
        }
    }

    void Initialize(const Core::Config* config)
    {
        g_config = config;
    }

    void Play(Core::ShakeKind kind, const RE::NiPoint3& at)
    {
        const auto* camera = RE::PlayerCamera::GetSingleton();
        if (!g_config || !camera || !camera->cameraRoot) return;
        const float distance = camera->cameraRoot->world.translate.GetDistance(at);
        if (const auto shake = Core::NextShake(kind, g_config->cameraShakeScale, distance, Playing())) {
            RE::ShakeCamera(shake->strength, at, shake->seconds);
        }
    }
}
