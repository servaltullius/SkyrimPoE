#include "PCH.h"
#include "runtime/CastShow.h"

#include "core/BuffShow.h"
#include "core/FieldSpells.h"
#include "runtime/BodyBend.h"
#include "runtime/FormIds.h"
#include "runtime/ModelEffects.h"
#include "runtime/SoundEffects.h"

#include <array>
#include <cmath>
#include <optional>
#include <span>

namespace SkyrimPoE::Runtime::CastShow
{
    namespace
    {
        using SoundEffects::SoundCue;

        // 준비 도중의 한 순간. at은 쏠 때를 1로 본 때다.
        struct Beat
        {
            double at{};
            float ground{};  // 발밑 모델의 크기. 0이면 띄우지 않는다.
            std::optional<SoundCue> sound;
        };
        struct Look
        {
            const char* charge{};  // 손에 모이는 것. 작게 시작해 쏠 때까지 커진다.
            const char* ground{};
            float groundSec{};
            float groundFirstPerson{};  // 1인칭에서 발밑 모델을 줄이는 배율. 눈높이까지 오르는 것은 시야를 가린다.
            bool replacesCastSound{};
            std::optional<SoundCue> gather;  // 준비하는 내내 깔리는 반복음. 쏠 때까지 커진다.
            std::span<const Beat> beats;
        };
        // 원작의 시간표에서 옮긴 때다. 화염구는 불길이 먼저 솟고 준비의 절반쯤에 시전음을 내며, 혜성은 냉기가 세 번 밀려들며 갈수록 커진다.
        constexpr std::array kFireballBeats{ Beat{ 0.0, 1.0f, SoundCue::FireballSurge }, Beat{ 0.52, 0.0f, SoundCue::FireballCast } };
        constexpr std::array kCometBeats{ Beat{ 0.04, 0.8f, SoundCue::CometSurge }, Beat{ 0.33, 0.9f, SoundCue::CometSwell },
            Beat{ 0.74, 1.0f, SoundCue::CometCrest } };
        constexpr Look kFireball{ ModelEffects::kFireballCharge, ModelEffects::kFireballFeet, Core::kFireballFeetSec, 1.0f, true, std::nullopt, kFireballBeats };
        constexpr Look kComet{ ModelEffects::kCometCharge, ModelEffects::kCometSurge, Core::kCometSurgeSec, 0.6f, false, SoundCue::CometGather, kCometBeats };
        constexpr float kChargeFrom = 0.25f;

        struct Shown
        {
            std::uint32_t serial{};
            double progress{ -1.0 };
            bool active{};
            std::uint8_t hands{};
        };
        std::array<Shown, 3> g_shown;

        const Look* LookOf(std::string_view gemId) noexcept
        {
            if (FormIds::Gen1SpellProjectileFor(gemId) == FormIds::kProjFireball) return &kFireball;
            if (Core::FieldKindOf(gemId) == Core::FieldKind::Comet) return &kComet;
            return nullptr;
        }

        std::uint64_t ChargeId(std::size_t key, std::size_t palm) { return key * 2 + palm; }

        // 손에 모인 것을 이번 화면의 손에 맞춘다.
        void FollowPalms()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return;
            for (std::size_t key = 0; key < g_shown.size(); ++key) {
                if (!g_shown[key].active) continue;
                for (std::size_t palm = 0; palm < 2; ++palm) {
                    const auto bit = static_cast<std::uint8_t>(1u << palm);
                    if ((g_shown[key].hands & bit) == 0) continue;
                    if (const auto at = PalmOf(*player, bit)) ModelEffects::MoveForDraw(ModelEffects::Owner::CastHand, ChargeId(key, palm), *at);
                }
            }
        }

        // 되풀이되는 모델이 늘 같은 쪽을 보지 않게 한다.
        RE::NiPoint3 Turned(std::uint32_t serial)
        {
            constexpr float kGoldenAngle = 2.39996f;
            const float turn = static_cast<float>(serial % 1000) * kGoldenAngle;
            return { std::sin(turn), std::cos(turn), 0.0f };
        }
    }

    void Install() { BodyBend::OnDraw(&FollowPalms); }

    bool InFirstPerson()
    {
        const auto* camera = RE::PlayerCamera::GetSingleton();
        return camera && camera->IsInFirstPerson();
    }

    std::optional<RE::NiPoint3> PalmOf(RE::PlayerCharacter& player, std::uint8_t hands)
    {
        static const std::array<RE::BSFixedString, 2> kNodes{ "NPC L MagicNode [LMag]", "NPC R MagicNode [RMag]" };
        auto* body = player.GetCurrent3D();
        RE::NiPoint3 sum{};
        float found = 0.0f;
        for (std::size_t i = 0; body && i < kNodes.size(); ++i) {
            if ((hands & (1u << i)) == 0) continue;
            if (const auto* node = body->GetObjectByName(kNodes[i])) {
                sum += node->world.translate;
                found += 1.0f;
            }
        }
        if (found == 0.0f) return std::nullopt;
        return sum / found;
    }

    bool Sounds(std::string_view gemId) noexcept
    {
        const auto* look = LookOf(gemId);
        return look && look->replacesCastSound;
    }

    void Follow(RE::PlayerCharacter& player, std::size_t key, std::uint8_t hands, std::string_view gemId, std::uint32_t serial, double progress)
    {
        const auto* look = LookOf(gemId);
        if (!look) return;
        auto& shown = g_shown[key];
        if (!shown.active || shown.serial != serial) shown = { serial, -1.0, true };
        shown.hands = hands;
        const bool firstPerson = InFirstPerson();
        std::uint32_t turn = serial;
        for (const auto& beat : look->beats) {
            ++turn;
            if (shown.progress >= beat.at || progress < beat.at) continue;
            if (beat.ground > 0.0f)
                ModelEffects::PlayOnPlayer(look->ground, 2.0f, beat.ground * (firstPerson ? look->groundFirstPerson : 1.0f), look->groundSec, Turned(turn));
            if (!beat.sound) continue;
            if (const auto palm = PalmOf(player, hands)) SoundEffects::Play(*beat.sound, *palm);
        }
        shown.progress = progress;

        const auto ready = static_cast<float>(progress);
        if (const auto palm = look->gather ? PalmOf(player, hands) : std::nullopt)
            SoundEffects::Hold(*look->gather, *palm, std::lerp(0.15f, 1.0f, ready * std::sqrt(ready)));

        const float grown = kChargeFrom + (1.0f - kChargeFrom) * ready;
        for (std::size_t palm = 0; palm < 2; ++palm) {
            const auto bit = static_cast<std::uint8_t>(1u << palm);
            if ((hands & bit) == 0) continue;
            if (const auto at = PalmOf(player, bit))
                ModelEffects::Hold(ModelEffects::Owner::CastHand, ChargeId(key, palm), look->charge, *at, grown * (firstPerson ? 0.5f : 1.0f));
        }
    }

    void Move(std::size_t from, std::size_t to)
    {
        const auto shown = g_shown[from];
        End(from);
        End(to);
        g_shown[to] = shown;
    }

    void End(std::size_t key)
    {
        auto& shown = g_shown[key];
        if (!shown.active) return;
        shown.active = false;
        for (std::size_t palm = 0; palm < 2; ++palm) ModelEffects::Drop(ModelEffects::Owner::CastHand, ChargeId(key, palm));
    }
}
