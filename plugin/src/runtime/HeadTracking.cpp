#include "PCH.h"
#include "runtime/HeadTracking.h"

#include "runtime/TrueDirectionalMovementAPI.h"

namespace SkyrimPoE::Runtime::HeadTracking
{
    namespace
    {
        // 추적을 멈춰도 고개는 동작 그래프의 이 비율만큼씩만 자세로 돌아간다. 원래 값(0.015)이면 돌기 시작하고 1~2초 동안 목이 꺾여 있어,
        // 회전 자세로 넘어가는 시간 안에 풀리게 올린다.
        constexpr float kReleaseGain = 0.2f;
        const RE::BSFixedString& ReleaseGainName()
        {
            static const RE::BSFixedString name{ "LookAtOffGain" };
            return name;
        }
        std::optional<float> g_ownReleaseGain;

        TDM_API::IVTDM1* RequestApi()
        {
            auto* api = static_cast<TDM_API::IVTDM1*>(TDM_API::RequestPluginAPI(TDM_API::InterfaceVersion::V1));
            SKSE::log::info("HeadTracking: True Directional Movement {}.", api ? "found" : "not found");
            return api;
        }
    }

    void Suppress(RE::PlayerCharacter* player, bool suppress)
    {
        static auto* const api = RequestApi();
        if (!api) return;

        if (!suppress) {
            (void)api->ReleaseDisableHeadtracking(SKSE::GetPluginHandle());
            if (const auto gain = std::exchange(g_ownReleaseGain, std::nullopt); gain && player) {
                player->SetGraphVariableFloat(ReleaseGainName(), *gain);
            }
            return;
        }

        (void)api->RequestDisableHeadtracking(SKSE::GetPluginHandle());
        if (!player) return;
        // 그 모드의 동작 패치가 없는 설치에서는 멈춘 뒤에도 마지막 프레임의 값이 남아 머리가 계속 돈다.
        player->AsActorState()->actorState2.headTracking = false;
        float gain = 0.0f;
        if (!g_ownReleaseGain && player->GetGraphVariableFloat(ReleaseGainName(), gain)) {
            g_ownReleaseGain = gain;
            player->SetGraphVariableFloat(ReleaseGainName(), std::max(gain, kReleaseGain));
        }
    }
}
