#include "PCH.h"
#include "runtime/MeleeReachRuntime.h"

#include "core/StatEngine.h"
#include "runtime/CallHook.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SkillExecution.h"

#include <functional>
#include <mutex>
#include <set>

namespace SkyrimPoE::Runtime::MeleeReachRuntime
{
    namespace
    {
        // Precision이 내보내는 첫 번째 인터페이스(PrecisionAPI.h, V1)에서 쓰는 부분. 가상 함수의 순서와 자료형이 그대로여야 한다.
        namespace Precision
        {
            enum class Result : std::uint8_t { OK, AlreadyRegistered, NotRegistered };
            enum class Collision : std::uint8_t { Default, Current, RightWeapon, LeftWeapon };
            struct HitModifier
            {
                std::uint8_t type;
                std::uint8_t operation;
                float value;
            };
            struct PreHitReturn
            {
                bool ignore = false;
                std::vector<HitModifier> modifiers;
            };
            struct HitData
            {
                RE::Actor* attacker;
                RE::TESObjectREFR* target;
            };
            using PreHit = std::function<PreHitReturn(const HitData&)>;

            class Interface
            {
            public:
                virtual Result AddPreHitCallback(SKSE::PluginHandle plugin, PreHit&& callback) noexcept = 0;
                virtual void AddPostHitCallback() noexcept = 0;
                virtual void AddPrePhysicsStepCallback() noexcept = 0;
                virtual void AddCollisionFilterComparisonCallback() noexcept = 0;
                virtual void RemovePreHitCallback() noexcept = 0;
                virtual void RemovePostHitCallback() noexcept = 0;
                virtual void RemovePrePhysicsStepCallback() noexcept = 0;
                virtual void RemoveCollisionFilterComparisonCallback() noexcept = 0;
                virtual float GetAttackCollisionCapsuleLength(RE::ActorHandle actor, Collision which) const noexcept = 0;
            };

            Interface* Request()
            {
                const auto library = REX::W32::GetModuleHandleA("Precision.dll");
                using Fn = void*(std::uint8_t version);
                const auto request = library ? reinterpret_cast<Fn*>(REX::W32::GetProcAddress(library, "RequestPluginAPI")) : nullptr;
                return request ? static_cast<Interface*>(request(0)) : nullptr;
            }
        }

        // 휘두르기 하나. 한 적은 원래 판정과 늘어난 구간을 합쳐 한 번만 맞는다.
        struct Swing
        {
            const RE::BGSAttackData* attack = nullptr;
            std::optional<Core::ReachSegment> tip;
            std::set<RE::FormID> native;    // Precision의 충돌체가 때린 적
            std::set<RE::FormID> extended;  // 늘어난 구간이 때린 적
        };

        using ReachFn = float (*)(RE::Actor*);

        std::mutex g_mutex;
        Swing g_swing;
        Counts g_counts;
        Core::StatEngine* g_engine = nullptr;
        Precision::Interface* g_precision = nullptr;
        std::array<std::atomic<ReachFn>, Addresses::kAeAttackReachSites.size()> g_originalReach{};

        const RE::BGSAttackData* CurrentAttack(const RE::Actor* actor)
        {
            const auto* process = actor ? actor->GetActorRuntimeData().currentProcess : nullptr;
            return process && process->high ? process->high->attackData.get() : nullptr;
        }

        struct ReachBonus
        {
            double multiplier = 1.0, units = 0.0;
            bool Active() const noexcept { return multiplier > 1.0 || units > 0.0; }
            double Factor(double base) const noexcept
            {
                return base > 0.0 ? multiplier * (1.0 + units / base) : 1.0;
            }
        };

        // 지금 휘두르는 손의 고정 거리와 무기 배율을 두 충돌 판정에 똑같이 적용한다.
        ReachBonus GetReachBonus(const Core::StatSnapshot& stats, const RE::BGSAttackData* attack)
        {
            const auto hand = static_cast<std::size_t>(attack && attack->IsLeftAttack() ? Core::AttackHand::Off : Core::AttackHand::Main);
            ReachBonus bonus{ 1.0 + std::max(0.0, stats.weaponLocal[hand].meleeStrikeRangeIncPct) / 100.0 };
            const auto& nodes = stats.passiveAilments.weaponNodes;
            if (!stats.passiveAilments.choiceRules || nodes.AddedRange(true, true) <= 0.0) return bonus;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return bonus;
            const auto kind = EquipmentSync::ClassifyHeldWeapon(player, hand != 0).kind;
            if (!Core::IsMeleeWeapon(kind)) return bonus;
            const bool sword = kind == Core::SkyrimWeaponKind::OneHandSword || kind == Core::SkyrimWeaponKind::TwoHandSword;
            bonus.units = nodes.AddedRange(sword, Core::IsTwoHanded(kind)) * 10.0 * Core::kPoe2ToSkyrimDistanceScale;
            return bonus;
        }

        template <std::size_t Site>
        float ReachThunk(RE::Actor* actor)
        {
            const auto original = g_originalReach[Site].load(std::memory_order_acquire);
            const float reach = original ? original(actor) : 0.0f;
            if (!actor || !actor->IsPlayerRef() || !g_engine || MapDeviceRuntime::IsUninstallCleanupActive()) return reach;
            const auto stats = g_engine->GetSnapshot();
            return stats ? reach * static_cast<float>(GetReachBonus(*stats, CurrentAttack(actor)).Factor(reach)) : reach;
        }

        Precision::PreHitReturn BeforePrecisionHit(const Precision::HitData& hit)
        {
            if (!hit.attacker || !hit.target || !hit.attacker->IsPlayerRef()) return {};
            const auto target = hit.target->GetFormID();
            std::scoped_lock lock(g_mutex);
            if (g_swing.extended.contains(target)) {
                ++g_counts.blockedRepeats;
                return { .ignore = true, .modifiers = {} };
            }
            g_swing.native.insert(target);
            return {};
        }

        RE::NiAVObject* WeaponNode(RE::PlayerCharacter* player, bool left)
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            auto* root = player->Get3D(camera && camera->IsInFirstPerson());
            return root ? root->GetObjectByName(left ? "SHIELD" : "WEAPON") : nullptr;
        }

        // Precision이 무기 뼈에 붙인 캡슐 가운데 가장 긴 것의 반지름. API가 주는 길이에는 양 끝의 둥근 부분이 들어 있지 않다.
        double CapsuleRadius(RE::NiAVObject* weapon)
        {
            auto* node = weapon->AsNode();
            if (!node) return 0.0;
            double longest = 0.0, radius = 0.0;
            for (const auto& child : node->GetChildren()) {
                auto* collision = child && child->collisionObject ? child->collisionObject->AsBhkNiCollisionObject() : nullptr;
                auto* body = collision && collision->body ? collision->body->AsBhkRigidBody() : nullptr;
                const auto* havok = body ? static_cast<const RE::hkpRigidBody*>(body->referencedObject.get()) : nullptr;
                const auto* shape = havok ? havok->GetShape() : nullptr;
                if (!shape || shape->type != RE::hkpShapeType::kCapsule) continue;
                const auto* capsule = static_cast<const RE::hkpCapsuleShape*>(shape);
                const double length = capsule->vertexA.GetDistance3(capsule->vertexB);
                if (length > longest) {
                    longest = length;
                    radius = capsule->radius;
                }
            }
            return radius * RE::bhkWorld::GetWorldScaleInverse();
        }

        Core::ReachSegment WeaponTip(const RE::NiAVObject* weapon, float length, double factor)
        {
            const auto direction = weapon->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            const Core::ReachPoint hand{ weapon->world.translate.x, weapon->world.translate.y, weapon->world.translate.z };
            const Core::ReachPoint along{ direction.x, direction.y, direction.z };
            return { Core::Along(hand, along, length), Core::Along(hand, along, length * factor) };
        }

        bool Unobstructed(RE::PlayerCharacter* player, RE::Actor* target)
        {
            const auto from = ProjectileGeometry::ActorAimCenter(player);
            const auto away = ProjectileGeometry::ActorAimCenter(target) - from;
            const float distance = ProjectileGeometry::VecLen(away);
            return distance < 1.0f || ProjectileRuntime::WallDistance(player, from, ProjectileGeometry::NormalizeVec(away), distance) >= distance;
        }
    }

    void Install(Core::StatEngine* engine)
    {
        g_engine = engine;
        const bool target = CallHook::Install(Addresses::kAeAttackReachSites[0], Addresses::kAeGetAttackReachId, g_originalReach[0], ReachFn{ &ReachThunk<0> });
        const bool hitFrame = CallHook::Install(Addresses::kAeAttackReachSites[1], Addresses::kAeGetAttackReachId, g_originalReach[1], ReachFn{ &ReachThunk<1> });
        g_precision = Addresses::IsVerifiedRuntime(REL::Module::get().version()) ? Precision::Request() : nullptr;
        if (g_precision && g_precision->AddPreHitCallback(SKSE::GetPluginHandle(), &BeforePrecisionHit) != Precision::Result::OK) {
            g_precision = nullptr;
        }
        g_counts.precision = g_precision != nullptr;
        SKSE::log::info("MeleeReach: target reach hook {}, hit frame reach hook {}, Precision {}.", target, hitFrame, g_counts.precision);
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        g_swing = {};
    }

    Counts GetCounts()
    {
        std::scoped_lock lock(g_mutex);
        return g_counts;
    }

    bool HasActiveCollision()
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        return g_precision && player &&
            g_precision->GetAttackCollisionCapsuleLength(player->GetHandle(), Precision::Collision::Current) > 0.0f;
    }

    void Tick()
    {
        if (!g_precision || !g_engine) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto stats = g_engine->GetSnapshot();
        const auto* attack = player && stats ? CurrentAttack(player) : nullptr;
        const auto bonus = attack ? GetReachBonus(*stats, attack) : ReachBonus{};
        const float length = bonus.Active() && !CycloneRuntime::IsActive() ?
            g_precision->GetAttackCollisionCapsuleLength(player->GetHandle(), Precision::Collision::Current) : 0.0f;
        const double factor = bonus.Factor(length);
        auto* weapon = factor > 1.0 ? WeaponNode(player, attack->IsLeftAttack()) : nullptr;
        const auto tip = weapon ? std::optional{ WeaponTip(weapon, length, factor) } : std::nullopt;
        const double thickness = weapon ? CapsuleRadius(weapon) : 0.0;

        std::optional<Core::ReachSegment> before;
        std::set<RE::FormID> struck;
        {
            std::scoped_lock lock(g_mutex);
            // 충돌체가 사라지거나 다음 공격으로 넘어가면 휘두르기가 끝난 것이다.
            if (!tip || g_swing.attack != attack) {
                // 이 갱신보다 먼저 Precision이 때린 적은 새 휘두르기의 것이므로 남긴다.
                auto native = tip ? std::move(g_swing.native) : std::set<RE::FormID>{};
                g_swing = { .attack = attack, .tip = std::nullopt, .native = std::move(native), .extended = {} };
            }
            if (!tip) return;
            before = std::exchange(g_swing.tip, tip);
            struck = g_swing.native;
            struck.insert(g_swing.extended.begin(), g_swing.extended.end());
            g_counts.capsuleLength = length;
            g_counts.capsuleRadius = static_cast<float>(thickness);
        }

        const float search = static_cast<float>(length * factor) + 200.0f;
        for (const auto& target : SkillExecution::CollectHostileTargets(player, player->GetPosition(), search)) {
            const auto id = target->GetFormID();
            const auto touches = [&](const Core::ReachBody& part) {
                return Core::SweptReachHits(before.value_or(*tip), *tip, Core::Widened(part, thickness));
            };
            if (struck.contains(id) || !std::ranges::any_of(ProjectileGeometry::BodyParts(target.get()), touches) ||
                !Unobstructed(player, target.get())) continue;
            {
                std::scoped_lock lock(g_mutex);
                g_swing.extended.insert(id);
                ++g_counts.extended;
            }
            SkillExecution::DealWeaponHit(player, target.get(), attack->IsLeftAttack());
        }
    }
}
