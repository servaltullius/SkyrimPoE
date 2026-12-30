#include "PCH.h"
#include "runtime/HitImpact.h"

#include "core/HitImpact.h"
#include "runtime/Addresses.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BodyNode.h"
#include "runtime/ModelEffects.h"
#include "runtime/UserSettingsStore.h"

#include <chrono>
#include <mutex>
#include <random>
#include <unordered_map>

namespace SkyrimPoE::Runtime::HitImpact
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        using Point = RE::NiPoint3;

        constexpr std::chrono::duration<double> kApart{ 0.1 };  // 같은 적에게서 피와 소리를 다시 내기까지
        constexpr std::uint32_t kBloodAtOnce = 6;               // 한 갱신에 피를 흘리는 적. 무리를 벨 때의 부담을 막는다
        constexpr std::uint32_t kSoundsAtOnce = 3;
        constexpr float kPush = 5.0f;                           // 가장 멀리 밀렸을 때의 거리
        constexpr float kLeanDeg = 5.0f;                        // 그때 기우는 각도
        constexpr float kSkin = 15.0f;                          // 몸 가운데에서 살갗까지

        struct Pending
        {
            RE::ActorHandle target, from;
            double lost{};
            bool blood{}, weapon{};
        };

        std::mutex g_lock;
        std::unordered_map<RE::FormID, Pending> g_pending;            // 다음 갱신에서 낼 타격. 적마다 하나로 묶는다
        std::unordered_map<RE::FormID, Clock::time_point> g_engine;   // 엔진이 마지막으로 직접 때린 때
        std::atomic_bool g_reset{ false };

        // 아래는 주 갱신에서만 쓴다.
        struct Body
        {
            RE::ActorHandle who;
            Core::HitJolt jolt;
            BodyNode node;
            Clock::time_point shown{};  // 마지막으로 피나 소리를 낸 때
        };
        std::unordered_map<RE::FormID, Body> g_bodies;
        Stats g_stats;

        // BGSImpactManager가 받는 사건. CommonLib에는 이름만 있다.
        struct CombatImpactEvent
        {
            const RE::HitData* hit;
        };

        // 손에 든 근접 무기. 활, 석궁, 지팡이면 없다.
        RE::TESObjectWEAP* MeleeWeapon(const RE::Actor& actor)
        {
            for (const bool left : { false, true }) {
                auto* form = actor.GetEquippedObject(left);
                auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
                if (weapon) return weapon->IsMelee() ? weapon : nullptr;
            }
            return nullptr;
        }

        // 평타가 맞았을 때 엔진이 채우는 것 가운데 피와 타격음이 읽는 칸
        RE::HitData MakeHit(const Pending& blow, RE::Actor& target, RE::Actor& player, RE::TESObjectWEAP* weapon, const Point& away)
        {
            static std::minstd_rand random{ 581 };
            std::uniform_real_distribution<float> spread{ -1.0f, 1.0f };
            const float scale = target.GetScale();
            const Point side{ -away.y, away.x, 0.0f };

            RE::HitData hit{};
            hit.hitPosition = ModelEffects::BodyCenter(target) - away * (kSkin * scale) + side * (8.0f * scale * spread(random)) +
                Point{ 0.0f, 0.0f, 18.0f * scale * spread(random) };
            hit.hitDirection = away;
            hit.aggressor = player.GetHandle();
            hit.target = blow.target;
            hit.weapon = weapon;
            hit.totalDamage = hit.physicalDamage = static_cast<float>(blow.lost);
            hit.sneakAttackBonus = 1.0f;
            hit.bonusHealthDamageMult = 1.0f;
            hit.skill = RE::ActorValue::kNone;
            hit.damageLimb = RE::BGSBodyPartDefs::LIMB_ENUM::kNone;
            return hit;
        }

        void Bleed(RE::Actor& target, RE::HitData& hit)
        {
            static const REL::Relocation<void(RE::Actor*, float, RE::HitData*)> bleed{ REL::ID(Addresses::kAeBloodSprayId) };
            bleed(&target, hit.totalDamage, &hit);
        }

        void Sound(const RE::HitData& hit)
        {
            auto* manager = RE::BGSImpactManager::GetSingleton();
            if (!manager) return;
            const CombatImpactEvent event{ &hit };
            static_cast<RE::BSTEventSink<RE::BGSCombatImpactEvent>*>(manager)->ProcessEvent(
                reinterpret_cast<const RE::BGSCombatImpactEvent*>(&event), nullptr);
        }

        Point Away(const RE::Actor& target, const RE::Actor& from)
        {
            auto away = target.GetPosition() - from.GetPosition();
            away.z = 0.0f;
            const float length = away.Length();
            if (length > 1.0f) return away / length;
            const float heading = from.GetAngleZ();
            return { std::sin(heading), std::cos(heading), 0.0f };
        }

        // 쓰러지거나 얼어붙은 몸은 밀지 않는다.
        bool CanSway(RE::Actor& actor)
        {
            const auto* state = actor.AsActorState();
            return actor.Is3DLoaded() && !actor.IsDead() && !actor.IsDisabled() && !actor.IsInKillMove() && !actor.IsOnMount() &&
                !actor.IsInRagdollState() && state && state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal &&
                !AilmentRuntime::IsFrozen(actor.GetFormID());
        }

        // 거인이나 드워븐 센추리온은 덜 밀린다.
        float Give(const RE::Actor& actor)
        {
            const auto* race = actor.GetRace();
            if (!race) return 1.0f;
            switch (race->data.raceSize.get()) {
            case RE::RACE_SIZE::kLarge: return 0.6f;
            case RE::RACE_SIZE::kExtraLarge: return 0.3f;
            default: return 1.0f;
            }
        }

        // 발을 축으로 (x, y) 쪽으로 기울인다.
        RE::NiMatrix3 Lean(float x, float y)
        {
            RE::NiMatrix3 turn;
            const float size = std::hypot(x, y);
            if (!(size > 0.0f)) return turn;
            const float angle = RE::deg_to_rad(kLeanDeg * size);
            const float c = std::cos(angle), s = std::sin(angle);
            const float kx = -y / size, ky = x / size;
            turn.entry[0][0] = c + kx * kx * (1.0f - c);
            turn.entry[0][1] = turn.entry[1][0] = kx * ky * (1.0f - c);
            turn.entry[1][1] = c + ky * ky * (1.0f - c);
            turn.entry[0][2] = ky * s;
            turn.entry[2][0] = -ky * s;
            turn.entry[1][2] = -kx * s;
            turn.entry[2][1] = kx * s;
            turn.entry[2][2] = c;
            return turn;
        }

        void Sway(Body& body, float dt)
        {
            const auto who = body.who.get();
            if (who && body.jolt.Moving() && CanSway(*who)) {
                body.jolt.Step(dt);
                if (body.jolt.Moving() &&
                    body.node.Set(*who, { body.jolt.X() * kPush, body.jolt.Y() * kPush, 0.0f }, Lean(body.jolt.X(), body.jolt.Y()))) return;
            }
            body.jolt = {};
            if (body.node.Moved()) body.node.Restore(who.get());
        }

        void Forget()
        {
            {
                std::scoped_lock lk(g_lock);
                g_pending.clear();
                g_engine.clear();
            }
            for (auto& [id, body] : g_bodies) body.node.Restore(body.who.get().get());
            g_bodies.clear();
        }
    }

    void Strike(RE::Actor& target, const Blow& blow)
    {
        if (!(blow.lost > 0.0) || !std::isfinite(blow.lost) || target.IsPlayerRef()) return;
        const auto handle = target.GetHandle();
        const auto from = blow.from ? blow.from->GetHandle() : RE::ActorHandle{};
        std::scoped_lock lk(g_lock);
        auto& pending = g_pending[target.GetFormID()];
        if (pending.target != handle) pending = { .target = handle };
        if (blow.lost >= pending.lost) {
            pending.lost = blow.lost;
            pending.from = from;
        }
        pending.blood |= blow.blood;
        pending.weapon |= blow.weapon;
    }

    void OnEngineHit(RE::Actor& target)
    {
        std::scoped_lock lk(g_lock);
        g_engine[target.GetFormID()] = Clock::now();
    }

    void Update(double dt)
    {
        if (g_reset.exchange(false)) Forget();
        const auto now = Clock::now();
        std::unordered_map<RE::FormID, Pending> blows;
        {
            std::scoped_lock lk(g_lock);
            blows.swap(g_pending);
            std::erase_if(g_engine, [&](const auto& hit) { return now - hit.second > std::chrono::duration<double>(Core::kEngineHitSec); });
            for (auto& [id, blow] : blows) {
                if (!(blow.blood || blow.weapon) || !g_engine.contains(id)) continue;
                blow.blood = blow.weapon = false;
                ++g_stats.byEngine;
            }
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto settings = UserSettingsStore::Get();
        auto* weapon = player && !blows.empty() ? MeleeWeapon(*player) : nullptr;
        static const bool knownBlood = REL::Module::get().version() == Addresses::kSupportedAeVersion;
        std::uint32_t bled = 0, sounded = 0;
        for (const auto& [id, blow] : blows) {
            const auto who = blow.target.get();
            if (!player || !who || !who->Is3DLoaded() || who->IsDisabled() || who->IsDeleted()) continue;
            const auto source = blow.from.get();
            const auto away = Away(*who, source ? *source : *player);
            auto& body = g_bodies[id];
            if (body.who != blow.target) body = { .who = blow.target };
            if (settings->hitJolt && CanSway(*who)) {
                body.jolt.Kick(away.x, away.y, Give(*who) * Core::JoltStrength(blow.lost / std::max(1.0f, who->GetActorValueMax(RE::ActorValue::kHealth))));
                ++g_stats.jolts;
            }

            const bool bleeds = blow.blood && knownBlood && bled < kBloodAtOnce;
            const bool sounds = blow.weapon && weapon && sounded < kSoundsAtOnce;
            if (!settings->hitImpact || !(bleeds || sounds) || now - body.shown < kApart) continue;
            body.shown = now;
            auto hit = MakeHit(blow, *who, *player, weapon, away);
            if (sounds) Sound(hit);
            if (bleeds) Bleed(*who, hit);
            sounded += sounds;
            bled += bleeds;
        }
        g_stats.sounds += sounded;
        g_stats.blood += bled;

        for (auto& [id, body] : g_bodies) Sway(body, static_cast<float>(dt));
        std::erase_if(g_bodies, [&](const auto& entry) { return !entry.second.node.Moved() && now - entry.second.shown > kApart; });
    }

    void Reset() { g_reset.store(true); }

    Stats GetStatsForTest() { return g_stats; }
}
