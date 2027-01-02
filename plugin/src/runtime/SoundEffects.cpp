#include "PCH.h"
#include "runtime/SoundEffects.h"

#include "runtime/FormIds.h"

#include <mutex>

namespace SkyrimPoE::Runtime::SoundEffects
{
    namespace
    {
        constexpr std::uint16_t kLoopFadeInMs = 250;
        constexpr std::uint16_t kLoopFadeOutMs = 400;
        // 엔진이 반복음을 스스로 끊었거나 시작하지 못했으면 이 간격으로 다시 튼다.
        constexpr double kLoopCheckSec = 1.0;

        struct Loop
        {
            RE::BSSoundHandle handle;
            bool active{};
            double nextCheck{};
            float volume{ 1.0f };
        };

        std::mutex g_mutex;
        Core::SoundScheduler g_scheduler;
        std::array<Loop, Core::kSoundCueCount> g_loops;  // 주 갱신 전용

        Core::SoundPoint ToPoint(const RE::NiPoint3& at) { return { at.x, at.y, at.z }; }

        auto* FormOf(std::size_t cue)
        {
            return FormIds::Lookup<RE::BGSSoundDescriptorForm>(FormIds::kSoundCueBase + static_cast<RE::FormID>(cue));
        }

        bool Prepare(RE::BSSoundHandle& handle, std::size_t cue, const Core::SoundPoint& at)
        {
            auto* audio = RE::BSAudioManager::GetSingleton();
            auto* sound = FormOf(cue);
            if (!sound && cue == static_cast<std::size_t>(SoundCue::PoisonBurst)) {
                sound = RE::TESForm::LookupByID<RE::BGSSoundDescriptorForm>(FormIds::kSfxVanillaVenomImpact);
            }
            return audio && sound && audio->GetSoundHandle(handle, sound) && handle.SetPosition(at.x, at.y, at.z);
        }

        void SetVolume(Loop& loop, float volume)
        {
            if (loop.volume != volume) loop.handle.SetVolume(loop.volume = volume);
        }

        void UpdateLoop(std::size_t cue, const std::optional<Core::HeldSound>& sound, double seconds)
        {
            auto& loop = g_loops[cue];
            if (!sound) {
                if (loop.active) loop.handle.FadeOutAndRelease(kLoopFadeOutMs);
                loop = {};
                return;
            }
            if (loop.active) {
                loop.handle.SetPosition(sound->at.x, sound->at.y, sound->at.z);
                SetVolume(loop, sound->volume);
            }
            loop.nextCheck -= seconds;
            if (loop.nextCheck > 0.0) return;
            loop.nextCheck = kLoopCheckSec;
            if (loop.active && loop.handle.IsPlaying()) return;
            loop = { .nextCheck = kLoopCheckSec };
            if (!Prepare(loop.handle, cue, sound->at)) return;
            SetVolume(loop, sound->volume);
            loop.active = loop.handle.FadeInPlay(kLoopFadeInMs);
        }
    }

    bool Has(SoundCue cue) { return FormOf(static_cast<std::size_t>(cue)) != nullptr; }

    void Play(SoundCue cue, const RE::NiPoint3& at, double delaySec)
    {
        std::scoped_lock lock(g_mutex);
        g_scheduler.Play(cue, ToPoint(at), delaySec);
    }

    void Hold(SoundCue cue, const RE::NiPoint3& at, float volume)
    {
        std::scoped_lock lock(g_mutex);
        g_scheduler.Hold(cue, { ToPoint(at), volume });
    }

    void Update(double seconds, bool paused)
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const bool inWorld = player && player->Is3DLoaded();
        if (paused && inWorld) return;
        Core::SoundScheduler::Frame frame;
        {
            std::scoped_lock lock(g_mutex);
            if (inWorld) frame = g_scheduler.Advance(seconds, ToPoint(player->GetPosition()));
            else g_scheduler.Clear();
        }
        for (const auto& [cue, at] : frame.started) {
            RE::BSSoundHandle handle;
            if (Prepare(handle, static_cast<std::size_t>(cue), at)) handle.Play();
        }
        for (std::size_t cue = 0; cue < g_loops.size(); ++cue) UpdateLoop(cue, frame.held[cue], seconds);
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        g_scheduler.Clear();
    }
}
