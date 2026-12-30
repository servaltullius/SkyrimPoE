#include "PCH.h"
#include "runtime/HeadTracking.h"

#include "core/HeadTrackingHold.h"
#include "runtime/TrueDirectionalMovementAPI.h"

namespace SkyrimPoE::Runtime::HeadTracking
{
    namespace
    {
        TDM_API::IVTDM1* RequestApi()
        {
            auto* api = static_cast<TDM_API::IVTDM1*>(TDM_API::RequestPluginAPI(TDM_API::InterfaceVersion::V1));
            SKSE::log::info("HeadTracking: True Directional Movement {}.", api ? "found" : "not found");
            return api;
        }

        // 고개가 동작 그래프의 자세로 돌아가는 비율
        const RE::BSFixedString& ReleaseGainName()
        {
            static const RE::BSFixedString name{ "LookAtOffGain" };
            return name;
        }

        struct PlayerHead
        {
            TDM_API::IVTDM1& api;
            RE::PlayerCharacter& player;

            bool Request() const
            {
                using enum TDM_API::APIResult;
                const auto result = api.RequestDisableHeadtracking(SKSE::GetPluginHandle());
                const bool granted = result == OK || result == AlreadyGiven;
                if (!granted) SKSE::log::info("HeadTracking: request refused ({}).", static_cast<int>(result));
                return granted;
            }

            void Release() const { (void)api.ReleaseDisableHeadtracking(SKSE::GetPluginHandle()); }

            // 그 모드의 동작 패치가 없는 설치에서는 멈춘 뒤에도 마지막 프레임의 값이 남아 머리가 계속 돈다.
            void StopHead() const { player.AsActorState()->actorState2.headTracking = false; }

            std::optional<float> Gain() const
            {
                float gain = 0.0f;
                return player.GetGraphVariableFloat(ReleaseGainName(), gain) ? std::optional(gain) : std::nullopt;
            }

            void SetGain(float gain) const { player.SetGraphVariableFloat(ReleaseGainName(), gain); }
        };
    }

    void Suppress(RE::PlayerCharacter* player, bool suppress)
    {
        static auto* const api = RequestApi();
        static Core::HeadTrackingHold hold;
        if (!api || !player) return;

        const PlayerHead head{ *api, *player };
        if (suppress) {
            hold.Hold(head);
        } else {
            hold.Release(head);
        }
    }
}
