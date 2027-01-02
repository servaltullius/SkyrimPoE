#include "PCH.h"
#include "runtime/BlastLight.h"

#include "core/BuffShow.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace SkyrimPoE::Runtime::BlastLight
{
    namespace
    {
        constexpr std::size_t kMost = 4;
        constexpr float kSameSpot = 150.0f;
        constexpr float kBrightness = 3.0f;
        // 터진 순간의 흰 주황과 다 식은 뒤의 붉은 주황
        constexpr std::array kHot{ 1.0f, 0.50f, 0.20f };
        constexpr std::array kCool{ 1.0f, 0.34f, 0.10f };

        struct Lit
        {
            RE::NiPointer<RE::NiPointLight> light;
            RE::NiPointer<RE::ShadowSceneNode> scene;  // 이 빛을 넣은 목록. 그사이 게임의 장면이 바뀌어도 넣은 곳에서 뺀다
            float age{};
        };

        // 게임이 끝날 때 엔진 객체를 뒤늦게 지우지 않도록 해제하지 않는다.
        std::array<Lit, kMost>& Lights()
        {
            static auto& lights = *new std::array<Lit, kMost>;
            return lights;
        }

        RE::ShadowSceneNode* Scene() { return RE::BSShaderManager::State::GetSingleton().shadowSceneNode[0]; }

        void PutOut(Lit& lit)
        {
            if (!lit.light) return;
            if (lit.scene) lit.scene->RemoveLight(lit.light.get());
            lit = {};
        }

        std::atomic_bool g_resetSoon{};
        void ResetIfAsked()
        {
            if (g_resetSoon.exchange(false)) Reset();
        }

        void Shine(const Lit& lit)
        {
            const float left = Core::BlastLightLeft(lit.age);
            auto& data = lit.light->GetLightRuntimeData();
            const auto mix = [left](std::size_t i) { return kCool[i] + (kHot[i] - kCool[i]) * left; };
            data.diffuse = { mix(0), mix(1), mix(2) };
            data.fade = kBrightness * left;
        }

        // 씬에 매달지 않은 빛이라 세계 자리도 직접 적는다.
        void Move(RE::NiPointLight& light, const RE::NiPoint3& at, float reach)
        {
            light.local.translate = at;
            light.world.translate = at;
            light.GetLightRuntimeData().radius = { reach, reach, reach };
            light.SetLightAttenuation(reach);
        }
    }

    void Flash(const RE::NiPoint3& at, float reach)
    {
        auto* scene = Scene();
        if (!scene || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z) || !std::isfinite(reach) || reach <= 0.0f) return;
        ResetIfAsked();
        auto& lights = Lights();
        // 게임이 장소를 옮기며 목록에서 뺐을 수 있다. 그런 빛은 되살려도 비추지 않는다.
        for (auto& one : lights)
            if (one.light && (one.scene.get() != scene || !scene->GetLight(one.light.get()))) PutOut(one);
        auto lit = std::ranges::find_if(lights, [&](const Lit& one) { return one.light && one.light->world.translate.GetDistance(at) < kSameSpot; });
        if (lit == lights.end()) {
            // 빈자리가 없으면 가장 오래 탄 것을 끄고 쓴다.
            lit = std::ranges::max_element(lights, {}, [](const Lit& one) { return one.light ? one.age : Core::kBlastLightSec; });
            PutOut(*lit);
            lit->light.reset(RE::NiPointLight::Create());
            if (!lit->light) return;
            Move(*lit->light, at, reach);
            Shine(*lit);
            RE::ShadowSceneNode::LIGHT_CREATE_PARAMS params{};
            params.dynamic = true;
            params.affectLand = true;
            params.affectWater = true;
            params.neverFades = true;
            params.fov = 1.0f;
            params.falloff = 1.0f;
            params.nearDistance = 5.0f;
            scene->AddLight(lit->light.get(), params);
            lit->scene.reset(scene);
            return;
        }
        lit->age = 0.0f;
        Move(*lit->light, at, reach);
        Shine(*lit);
    }

    void Update(float dt)
    {
        ResetIfAsked();
        for (auto& lit : Lights()) {
            if (!lit.light) continue;
            lit.age += dt;
            if (lit.age >= Core::kBlastLightSec) PutOut(lit);
            else Shine(lit);
        }
    }

    void Reset()
    {
        for (auto& lit : Lights()) PutOut(lit);
    }

    void ResetSoon() { g_resetSoon.store(true); }
}
