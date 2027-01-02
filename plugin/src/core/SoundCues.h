#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

// 위치에서 나는 스킬 소리의 목록과 재생 규칙. 어떤 파일을 어떤 크기로 낼지는 data/sound/cues.json과 ESP의 SNDR 폼이 정한다.
namespace SkyrimPoE::Core
{
    enum class SoundCue : std::uint8_t
    {
        CastLightning, CastFire, CastCold, CastDarts, NovaCold, Snap, Beam, Thunder,
        VolleyArrows, ArrowFall, ArrowHit, VolleyHail, HailFall, HailHit,
        RemnantFire, RemnantCold, RemnantLightning, CollectFire, CollectCold, CollectLightning,
        IdleFire, IdleCold, IdleLightning, GroundFire, GroundCold, DartCharge, PoisonBurst, StormCharge,
        AuraSilver, AuraBlue, AuraCold, AuraFire, AuraLightning, AuraGreen, AuraPlague, AuraGold, AuraElemental,
        MetaTrigger, IronNova, IronNovaStrong, ArcticShield, TimeOfNeed,
        CycloneWhoosh, CycloneWhooshSlow, CycloneLoop, CycloneFire, CycloneCold, CycloneLightning,
        BannerPlant, BannerLoop, MarkCast, MarkActivate, OfferingRaise, OfferingBreak, Tailwind, FragmentShot, FragmentShatter,
        Eviscerate, EngageRiposte, SandBurst, SandLoop, ShockAwe, RendDash, BloodBurst, SmokeScreen,
        Eclipse, WhirlingDaggers, LeapLaunch, LeapLand, Intimidate, BarrageReady, GasBurst, SnipeReady,
        SnipeBurst, IceMarkBurst, FrostPulse, FrostBomb, CurseWeakness, CurseDespair, WindDance, GhostDance,
        EvisOpen, EvisFinish, ChargeSpend, InfuseSpend, GloryReady, ParryOpen, ShadowStrike, EchoStrike, ArmourBreak,
        VineBind, InfernalCry, CometFall, CollectMana, ManaTempest, AvatarRise, BladeBurst, FrostHit, EvisEnd, KnifeThrow,
        FrostNock, FireBurst, ForgeSlam, OilIgnite, FireSpray, FirestormHit, BombBurst, Contagion, ShadowBurst,
        GroundBreak, TornadoStart, TornadoLoop, BladeSwing, DaggerSlash, WallRise, WallBreak, EvisDash, EvisBurst,
        FireballBurst, FireboltHit, FireballFizzle, FireballCast, FireballBoom, FireboltFlight, CometSurge, CometSwell, CometCrest, CometGather, FireballSurge, Count
    };
    inline constexpr std::size_t kSoundCueCount = static_cast<std::size_t>(SoundCue::Count);

    struct SoundCueRule
    {
        std::string_view id;  // cues.json과 같은 이름, 같은 순서
        double minGapSec{};   // 같은 소리를 다시 낼 수 있을 때까지의 시간. 한꺼번에 몰린 소리는 가까운 것 하나만 난다.
    };
    inline constexpr std::array<SoundCueRule, kSoundCueCount> kSoundCueRules{ {
        { "cast_lightning", 0.06 }, { "cast_fire", 0.06 }, { "cast_cold", 0.06 }, { "cast_darts", 0.06 },
        { "nova_cold", 0.10 }, { "snap", 0.06 }, { "beam", 0.22 }, { "thunder", 0.12 },
        { "volley_arrows", 0.06 }, { "arrow_fall", 0.05 }, { "arrow_hit", 0.05 },
        { "volley_hail", 0.06 }, { "hail_fall", 0.05 }, { "hail_hit", 0.05 },
        { "remnant_fire", 0.15 }, { "remnant_cold", 0.15 }, { "remnant_lightning", 0.15 },
        { "collect_fire", 0.10 }, { "collect_cold", 0.10 }, { "collect_lightning", 0.10 },
        { "idle_fire" }, { "idle_cold" }, { "idle_lightning" }, { "ground_fire" }, { "ground_cold" },
        { "dart_charge", 0.10 }, { "poison_burst", 0.08 }, { "storm_charge", 0.12 },
        { "aura_silver", 0.20 }, { "aura_blue", 0.20 }, { "aura_cold", 0.20 }, { "aura_fire", 0.20 }, { "aura_lightning", 0.20 },
        { "aura_green", 0.20 }, { "aura_plague", 0.20 }, { "aura_gold", 0.20 }, { "aura_elemental", 0.20 },
        { "meta_trigger", 0.15 }, { "iron_nova", 0.10 }, { "iron_nova_strong", 0.10 }, { "arctic_shield", 0.10 }, { "time_of_need", 0.20 },
        { "cyclone_whoosh", 0.12 }, { "cyclone_whoosh_slow", 0.12 },
        { "cyclone_loop" }, { "cyclone_fire" }, { "cyclone_cold" }, { "cyclone_lightning" },
        { "banner_plant", 0.20 }, { "banner_loop" }, { "mark_cast", 0.10 }, { "mark_activate", 0.08 },
        { "offering_raise", 0.20 }, { "offering_break", 0.20 }, { "tailwind", 0.20 }, { "fragment_shot", 0.06 }, { "fragment_shatter", 0.08 },
        { "eviscerate", 0.05 }, { "engage_riposte", 0.10 }, { "sand_burst", 0.20 }, { "sand_loop" }, { "shock_awe", 0.20 },
        { "rend_dash", 0.08 }, { "blood_burst", 0.08 }, { "smoke_screen", 0.20 }, { "eclipse", 0.30 }, { "whirling_daggers", 0.10 },
        { "leap_launch", 0.15 }, { "leap_land", 0.10 }, { "intimidate", 0.30 }, { "barrage_ready", 0.15 }, { "gas_burst", 0.08 },
        { "snipe_ready", 0.15 }, { "snipe_burst", 0.08 }, { "ice_mark_burst", 0.08 }, { "frost_pulse", 0.08 }, { "frost_bomb", 0.08 },
        { "curse_weakness", 0.15 }, { "curse_despair", 0.15 }, { "wind_dance", 0.15 }, { "ghost_dance", 0.20 },
        { "evis_open", 0.10 }, { "evis_finish", 0.12 }, { "charge_spend", 0.25 }, { "infuse_spend", 0.25 }, { "glory_ready", 0.50 },
        { "parry_open", 0.15 }, { "shadow_strike", 0.12 }, { "echo_strike", 0.10 }, { "armour_break", 0.12 }, { "vine_bind", 0.15 },
        { "infernal_cry", 0.30 }, { "comet_fall", 0.15 }, { "collect_mana", 0.10 }, { "mana_tempest", 0.30 }, { "avatar_rise", 0.30 },
        { "blade_burst", 0.10 }, { "frost_hit", 0.15 }, { "evis_end", 0.30 }, { "knife_throw", 0.08 },
        { "frost_nock", 0.15 }, { "fire_burst", 0.08 }, { "forge_slam", 0.15 }, { "oil_ignite", 0.15 }, { "fire_spray", 0.10 },
        { "firestorm_hit", 0.12 }, { "bomb_burst", 0.12 }, { "contagion", 0.15 }, { "shadow_burst", 0.12 }, { "ground_break", 0.10 },
        { "tornado_start", 0.20 }, { "tornado_loop" }, { "blade_swing", 0.10 }, { "dagger_slash", 0.06 }, { "wall_rise", 0.30 }, { "wall_break", 0.12 }, { "evis_dash", 0.05 }, { "evis_burst", 0.30 },
        { "fireball_burst", 0.08 }, { "firebolt_hit", 0.05 }, { "fireball_fizzle", 0.10 }, { "fireball_cast", 0.06 }, { "fireball_boom", 0.08 }, { "firebolt_flight", 0.08 }, { "comet_surge", 0.10 }, { "comet_swell", 0.10 }, { "comet_crest", 0.10 },
        { "comet_gather" }, { "fireball_surge", 0.10 },
    } };

    // 간격이 없는 소리는 이어지는 동안 되풀이되는 반복음이다. 멈춰 줄 주체가 있어야 하므로 Hold로만 낸다.
    [[nodiscard]] constexpr bool IsLoop(SoundCue cue) noexcept
    {
        return cue < SoundCue::Count && !(kSoundCueRules[static_cast<std::size_t>(cue)].minGapSec > 0.0);
    }

    struct SoundPoint
    {
        float x{}, y{}, z{};
        [[nodiscard]] constexpr float DistanceSquared(const SoundPoint& other) const noexcept
        {
            const float dx = x - other.x, dy = y - other.y, dz = z - other.z;
            return dx * dx + dy * dy + dz * dz;
        }
    };

    // 이어지는 반복음의 자리와, 파일에 대한 크기의 배율.
    struct HeldSound
    {
        SoundPoint at;
        float volume{ 1.0f };
    };

    // 요청을 모았다가 갱신마다 낼 소리만 고른다.
    class SoundScheduler
    {
    public:
        static constexpr std::size_t kMaxPending = 64;

        struct Start
        {
            SoundCue cue{};
            SoundPoint at;
        };
        struct Frame
        {
            std::vector<Start> started;
            // 이번 갱신에 이어져야 하는 반복음. 종류마다 듣는 사람에게 가장 가까운 하나다. 없으면 멈춘다.
            std::array<std::optional<HeldSound>, kSoundCueCount> held;
        };

        void Play(SoundCue cue, const SoundPoint& at, double delaySec = 0.0)
        {
            if (cue < SoundCue::Count && !IsLoop(cue) && m_pending.size() < kMaxPending) m_pending.push_back({ { cue, at }, delaySec });
        }

        // 반복음. 갱신마다 부르는 동안만 이어진다.
        void Hold(SoundCue cue, const HeldSound& sound)
        {
            if (IsLoop(cue)) m_holds.emplace_back(cue, sound);
        }

        [[nodiscard]] Frame Advance(double seconds, const SoundPoint& listener)
        {
            Frame frame;
            m_clock += seconds;
            for (auto& entry : m_pending) entry.delaySec -= seconds;
            const auto waiting = std::ranges::stable_partition(m_pending, [](const Pending& p) { return p.delaySec <= 0.0; });
            std::vector<Pending> due(m_pending.begin(), waiting.begin());
            m_pending.erase(m_pending.begin(), waiting.begin());
            std::ranges::stable_sort(due, {}, [&](const Pending& p) { return p.start.at.DistanceSquared(listener); });
            for (const auto& [start, delay] : due) {
                auto& ready = m_readyAt[static_cast<std::size_t>(start.cue)];
                if (m_clock < ready) continue;
                ready = m_clock + kSoundCueRules[static_cast<std::size_t>(start.cue)].minGapSec;
                frame.started.push_back(start);
            }
            for (const auto& [cue, sound] : m_holds) {
                auto& nearest = frame.held[static_cast<std::size_t>(cue)];
                if (!nearest || sound.at.DistanceSquared(listener) < nearest->at.DistanceSquared(listener)) nearest = sound;
            }
            m_holds.clear();
            return frame;
        }

        void Clear() { *this = {}; }

    private:
        struct Pending
        {
            Start start;
            double delaySec{};
        };
        std::vector<Pending> m_pending;
        std::vector<std::pair<SoundCue, HeldSound>> m_holds;
        std::array<double, kSoundCueCount> m_readyAt{};
        double m_clock{};
    };
}
