#include "PCH.h"
#include "runtime/HitImpact.h"

#include "core/BuffShow.h"
#include "core/HitImpact.h"
#include "runtime/Addresses.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BodyBend.h"
#include "runtime/BodyNode.h"
#include "runtime/BodyTurn.h"
#include "runtime/ModelEffects.h"
#include "runtime/UserSettingsStore.h"

#include <array>
#include <atomic>
#include <chrono>
#include <mutex>
#include <numbers>
#include <random>
#include <unordered_map>

namespace SkyrimPoE::Runtime::HitImpact
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        using Point = RE::NiPoint3;

        constexpr std::chrono::duration<double> kApart{ 0.1 };  // 같은 적에게서 피와 소리를 다시 내기까지
        constexpr std::uint32_t kBloodAtOnce = 6;               // 한 갱신에 핏자국을 남기는 적. 무리를 벨 때의 부담을 막는다
        constexpr std::uint32_t kSoundsAtOnce = 3;
        constexpr std::uint32_t kMarksAtOnce = 10;              // 한 갱신에 이펙트를 띄우는 적
        // 등뼈가 사람과 다른 몸. 허리를 꺾을 수 없어 통째로 민다.
        constexpr float kPush = 8.0f;                           // 가장 멀리 밀렸을 때의 거리
        constexpr float kLeanDeg = 8.0f;                        // 그때 기우는 각도
        constexpr float kTwistDeg = 9.0f;                       // 그때 몸이 돌아가는 각도

        struct Pending
        {
            RE::ActorHandle target;
            Point away;  // 때린 쪽에서 멀어지는 방향. 순간이동하며 때린 쪽은 다음 갱신에서 이미 다른 곳에 있다
            double lost{};
            Core::DamageType type{};
            bool physical{}, blood{}, weapon{}, landed{}, byEngine{}, blast{};
            std::optional<Point> at;  // 닿은 자리. 모르면 비어 있다
        };

        std::mutex g_lock;
        std::unordered_map<RE::FormID, Pending> g_pending;            // 다음 갱신에서 낼 타격. 적마다 하나로 묶는다
        std::unordered_map<RE::FormID, Clock::time_point> g_engine;   // 엔진이 마지막으로 직접 때린 때
        std::atomic_bool g_reset{ false };
        thread_local const Contact* t_contact = nullptr;
        thread_local const Blast* t_blast = nullptr;

        // 아래는 주 갱신에서만 쓴다.
        struct Body
        {
            RE::ActorHandle who;
            Core::HitBend jolt;
            BodyNode node;
            float twist{};              // 맞은 쪽으로 몸이 돌아가는 방향
            bool bends{};               // 허리가 꺾이는 몸
            Clock::time_point shown{};  // 마지막으로 이펙트나 소리를 낸 때
        };
        std::unordered_map<RE::FormID, Body> g_bodies;
        Stats g_stats;
        std::atomic_uint32_t g_blocked{ 0 };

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

        // -1에서 1까지. 주 갱신에서만 쓴다.
        float Spread()
        {
            static std::minstd_rand random{ 581 };
            return std::uniform_real_distribution<float>{ -1.0f, 1.0f }(random);
        }

        // 몸집마다 다른 것
        struct Build
        {
            float give;  // 밀리는 정도. 거인이나 드워븐 센추리온은 덜 밀린다
            float skin;  // 몸 가운데에서 살갗까지
            float mark;  // 맞은 자리 이펙트의 크기
        };
        Build BuildOf(const RE::Actor& actor)
        {
            const auto* race = actor.GetRace();
            switch (race ? race->data.raceSize.get() : RE::RACE_SIZE::kMedium) {
            case RE::RACE_SIZE::kSmall: return { 1.0f, 13.0f, 0.8f };
            case RE::RACE_SIZE::kLarge: return { 0.6f, 36.0f, 1.4f };
            case RE::RACE_SIZE::kExtraLarge: return { 0.3f, 60.0f, 2.0f };
            default: return { 1.0f, 21.0f, 1.0f };
            }
        }

        // 닿은 자리를 알면 그 높이의 살갗, 모르면 때린 쪽의 살갗. 그때는 맞을 때마다 조금씩 다른 자리다.
        Point WoundOn(const RE::Actor& target, const Point& away, const std::optional<Point>& at)
        {
            const float scale = target.GetScale();
            const auto build = BuildOf(target);
            constexpr float kLowest = 26.0f;  // 이펙트를 띄우는 가장 낮은 자리. 몸 가운데에서 잰다
            constexpr float kNear = 6.0f;     // 몸 가운데에서 살갗까지의 이 배수보다 멀면 몸에 닿은 자리가 아니다
            const auto middle = ModelEffects::BodyCenter(target);
            if (at && middle.GetDistance(*at) < kNear * build.skin * scale) {
                // 몸속을 겨눈 자리는 살갗까지 끌어낸다. 안에서는 섬광이 몸에 가린다.
                const float deep = build.skin * scale - (middle - *at).Dot(away);
                auto wound = *at - away * std::max(0.0f, deep);
                // 바닥을 기는 투사체는 발목에 닿는다. 거기서는 풀과 얼음에 묻혀 보이지 않으므로 허벅지까지 올린다.
                wound.z = std::max(wound.z, middle.z - kLowest * build.mark * scale);
                return wound;
            }
            const Point side{ -away.y, away.x, 0.0f };
            return middle - away * (build.skin * scale) + side * (9.0f * scale * build.mark * Spread()) +
                Point{ 0.0f, 0.0f, 18.0f * scale * build.mark * Spread() };
        }

        // 붉은 피를 흘리는 몸. 뼈, 쇠, 돌, 껍데기, 유령으로 된 종족은 맞았을 때 쓰는 재질이 살갗이 아니다.
        bool Bleeds(const RE::Actor& actor)
        {
            constexpr RE::FormID kSkin = 0x00012F3F, kDragon = 0x0005ADD4, kAlduin = 0x000E7714;  // Skyrim.esm
            const auto* base = actor.GetActorBase();
            const auto* race = actor.GetRace();
            if (!GoreAllowed() || !race || (base && !base->Bleeds()) || race->data.flags.any(RE::RACE_DATA::Flag::kDontShowBloodSpray)) return false;
            const auto* material = race->bloodImpactMaterial;
            for (int depth = 0; material && depth < 8; ++depth, material = material->parentType) {
                if (const auto id = material->GetFormID(); id == kSkin || id == kDragon || id == kAlduin) return true;
            }
            return false;
        }

        // 철퇴, 전투 망치, 맨손
        bool IsBlunt(const RE::Actor& actor)
        {
            const auto* form = actor.GetEquippedObject(false);
            if (!form) return true;
            const auto* weapon = form->As<RE::TESObjectWEAP>();
            return weapon && (weapon->IsOneHandedMace() || weapon->IsHandToHandMelee() || weapon->HasKeywordString("WeapTypeWarhammer"));
        }

        // 맞은 자리의 섬광과 핏줄기
        bool ShowMark(const Pending& blow, const RE::Actor& target, const Point& wound, const Point& away, bool blunt, double lifeRatio)
        {
            static constexpr std::array<const char*, static_cast<std::size_t>(Core::HitMark::Count)> kModels{ ModelEffects::kHitCut,
                ModelEffects::kHitCrush, ModelEffects::kHitHard, ModelEffects::kHitFire, ModelEffects::kHitCold, ModelEffects::kHitLightning,
                ModelEffects::kHitChaos };
            constexpr float kReach = 100.0f;
            auto marks = Core::MarksFor(blow.type, blow.physical, blow.blood && Bleeds(target), blunt);
            if (blow.landed) marks.body.reset();
            const float size = Core::MarkScale(lifeRatio) * BuildOf(target).mark * target.GetScale();
            const auto show = [&](Core::HitMark mark, float share) {
                // 베인 줄은 비스듬하고, 나머지는 아무 쪽으로나 돈다.
                const float turn = Spread();
                const float roll = mark == Core::HitMark::Cut ? std::copysign(0.35f + 0.75f * std::abs(turn), turn) : std::numbers::pi_v<float> * turn;
                return ModelEffects::PlayAlong(kModels[static_cast<std::size_t>(mark)], wound, wound + away * (kReach * size * share), kReach,
                    Core::kHitMarkSec, roll);
            };
            const bool body = marks.body && show(*marks.body, 1.0f);
            const bool element = marks.element && show(*marks.element, marks.body ? 0.8f : 1.0f);
            return body || element;
        }

        // 평타가 맞았을 때 엔진이 채우는 것 가운데 핏자국과 타격음이 읽는 칸
        RE::HitData MakeHit(const Pending& blow, RE::Actor& player, RE::TESObjectWEAP* weapon, const Point& wound, const Point& away)
        {
            RE::HitData hit{};
            hit.hitPosition = wound;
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

        void Sway(Body& body, float dt)
        {
            const auto who = body.who.get();
            if (who && body.jolt.Moving() && CanSway(*who)) {
                body.jolt.Step(dt);
                const auto& chest = body.jolt.Chest();
                const float x = chest.X(), y = chest.Y(), twist = body.twist * std::hypot(x, y);
                if (body.jolt.Moving() && body.bends) {
                    BodyBend::Set(body.who, { x, y, body.jolt.LagX(), body.jolt.LagY(), twist });
                    return;
                }
                if (body.jolt.Moving() && body.node.Set(*who, { x * kPush, y * kPush, 0.0f },
                        Tilt(x, y, kLeanDeg) * Turn(twist * kTwistDeg))) return;
            }
            body.jolt = {};
            if (body.bends) BodyBend::Drop(body.who);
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
            BodyBend::Clear();
        }
    }

    bool GoreAllowed()
    {
        const auto* setting = RE::GetINISetting("bDisableAllGore:General");
        return !setting || !setting->GetBool();
    }

    void CutThrough(const RE::Actor* victim, const Point& feet, const Point& blow)
    {
        const auto wound = victim && victim->Is3DLoaded() ? ModelEffects::BodyCenter(*victim) : feet + Point{ 0, 0, 78 };
        if (!GoreAllowed() || (victim && !Bleeds(*victim))) {
            ModelEffects::Play(ModelEffects::kEvisMark, wound, 1.8f, Core::kEvisMarkSec, blow);
            return;
        }
        ModelEffects::Play(ModelEffects::kEvisFinish, wound, 1.0f, Core::kEvisFinishSec, blow);
        ModelEffects::Play(ModelEffects::kEvisPool, feet, 1.0f, Core::kEvisPoolSec, blow);
    }

    void Spurt(const RE::Actor& target, const Point& wound, const Point& blow, const Core::FloorNormal& up)
    {
        if (Bleeds(target)) ModelEffects::Play(ModelEffects::kEvisGore, wound, BuildOf(target).mark * target.GetScale(), Core::kEvisGoreSec, blow, up);
    }

    void Burst(const RE::Actor& target, const Point& from)
    {
        const auto wound = ModelEffects::BodyCenter(target);
        auto away = wound - from;
        away.z = 0.0f;
        if (!(away.Length() > 1.0f)) away = { 0.0f, 1.0f, 0.0f };
        const float size = BuildOf(target).mark * target.GetScale();
        if (Bleeds(target)) ModelEffects::Play(ModelEffects::kEvisBloom, wound, size, Core::kEvisBloomSec, away);
        else ModelEffects::Play(ModelEffects::kEvisMark, wound, 1.4f * size, Core::kEvisMarkSec, away);
    }

    Contact::Contact(const RE::Actor& target, const RE::NiPoint3& at) :
        target_(target.GetFormID()), at_(at), outer_(std::exchange(t_contact, this))
    {}

    Contact::~Contact() { t_contact = outer_; }

    Blast::Blast(const RE::NiPoint3& center, const RE::NiPoint3& travel) :
        center_(center), travel_(travel.x, travel.y, 0.0f), outer_(std::exchange(t_blast, this))
    {}

    Blast::~Blast() { t_blast = outer_; }

    Point OnSkin(const RE::Actor& target, const Point& at)
    {
        const auto build = BuildOf(target);
        const auto middle = ModelEffects::BodyCenter(target);
        const float scale = target.GetScale(), skin = build.skin * scale;
        auto out = at - middle;
        if (!std::isfinite(out.Length())) return middle;
        if (const float reach = std::hypot(out.x, out.y); reach > skin) {
            out.x *= skin / reach;
            out.y *= skin / reach;
        }
        constexpr float kThigh = 26.0f, kNeck = 34.0f;  // 몸 가운데에서 잰다
        out.z = std::clamp(out.z, -kThigh * build.mark * scale, kNeck * build.mark * scale);
        return middle + out;
    }

    void Strike(RE::Actor& target, const Blow& blow)
    {
        if (!(blow.lost > 0.0) || !std::isfinite(blow.lost) || target.IsPlayerRef()) return;
        const auto handle = target.GetHandle();
        const RE::Actor* from = blow.from ? blow.from : RE::PlayerCharacter::GetSingleton();
        auto away = from ? Away(target, *from) : Point{ 0.0f, 1.0f, 0.0f };
        if (t_blast) {
            constexpr float kTouching = 40.0f;
            auto out = target.GetPosition() - t_blast->center_;
            out.z = 0.0f;
            if (const float length = out.Length(); length > kTouching) away = out / length;
            else if (const float speed = t_blast->travel_.Length(); speed > 0.01f) away = t_blast->travel_ / speed;
        }
        std::scoped_lock lk(g_lock);
        auto& pending = g_pending[target.GetFormID()];
        if (pending.target != handle) pending = { .target = handle };
        if (blow.lost >= pending.lost) {
            pending.lost = blow.lost;
            pending.type = blow.type;
            if (!pending.blast) pending.away = away;
        }
        // 직접 부딪힌 것과 폭발을 함께 맞으면 폭발이 민다.
        if (t_blast) pending.away = away;
        for (const auto* contact = t_contact; contact; contact = contact->outer_) {
            if (contact->target_ != target.GetFormID()) continue;
            pending.at = contact->at_;
            break;
        }
        pending.physical |= blow.physical;
        pending.blood |= blow.blood;
        pending.weapon |= blow.weapon;
        pending.landed |= blow.landed;
        pending.blast |= t_blast != nullptr;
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
                blow.byEngine = g_engine.contains(id);
                g_stats.byEngine += blow.byEngine;
                g_stats.landed += blow.landed;
            }
        }

        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto settings = UserSettingsStore::Get();
        auto* weapon = player && !blows.empty() ? MeleeWeapon(*player) : nullptr;
        const bool blunt = player && !blows.empty() && IsBlunt(*player);
        static const bool knownBlood = REL::Module::get().version() == Addresses::kSupportedAeVersion;
        std::uint32_t bled = 0, sounded = 0, marked = 0;
        for (const auto& [id, blow] : blows) {
            const auto who = blow.target.get();
            if (!player || !who || !who->Is3DLoaded() || who->IsDisabled() || who->IsDeleted()) continue;
            const auto away = blow.away;
            auto& body = g_bodies[id];
            if (body.who != blow.target) body = { .who = blow.target };
            const double lifeRatio = blow.lost / std::max(1.0f, who->GetActorValueMax(RE::ActorValue::kHealth));
            const bool sways = CanSway(*who);
            if (settings->hitJolt && sways) {
                if (!body.jolt.Moving()) {
                    body.twist = std::copysign(1.0f, Spread());
                    body.bends = BodyBend::Fits(*who);
                }
                body.jolt.Kick(away.x, away.y, BuildOf(*who).give * Core::JoltStrength(lifeRatio), blow.blast);
                ++g_stats.jolts;
            }
            g_stats.held += !sways;

            if (!settings->hitImpact || blow.byEngine || now - body.shown < kApart) continue;
            body.shown = now;
            const auto wound = WoundOn(*who, away, blow.at);
            if (marked < kMarksAtOnce) marked += ShowMark(blow, *who, wound, away, blunt, lifeRatio);
            const bool bleeds = !blow.landed && blow.physical && blow.blood && knownBlood && bled < kBloodAtOnce;
            const bool sounds = !blow.landed && blow.weapon && weapon && sounded < kSoundsAtOnce;
            if (!bleeds && !sounds) continue;
            auto hit = MakeHit(blow, *player, weapon, wound, away);
            if (sounds) Sound(hit);
            if (bleeds) Bleed(*who, hit);
            sounded += sounds;
            bled += bleeds;
        }
        g_stats.marks += marked;
        g_stats.sounds += sounded;
        g_stats.blood += bled;

        for (auto& [id, body] : g_bodies) Sway(body, static_cast<float>(dt));
        std::erase_if(g_bodies, [&](const auto& entry) { return !entry.second.jolt.Moving() && !entry.second.node.Moved() && now - entry.second.shown > kApart; });
    }

    void Reset() { g_reset.store(true); }

    void NoteBlocked() { g_blocked.fetch_add(1, std::memory_order_relaxed); }

    Stats GetStatsForTest()
    {
        auto stats = g_stats;
        stats.blocked = g_blocked.load(std::memory_order_relaxed);
        return stats;
    }
}
