#include "PCH.h"
#include "core/HitImpact.h"
#include "core/PopularSupports.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/BodyLook.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/MetaRuntime.h"
#include "runtime/SkillExecution.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BloodLossRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/FormIds.h"
#include "runtime/HitImpact.h"
#include "runtime/HitReaction.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/TotemWorld.h"
#include "runtime/WarcryRuntime.h"

#include <array>
#include <unordered_map>
#include <utility>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        Core::KillTracker* g_killTracker = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        thread_local std::uint32_t t_pluginDirectDamageDepth = 0;

        struct DirectDamageScope
        {
            DirectDamageScope() noexcept { ++t_pluginDirectDamageDepth; }
            ~DirectDamageScope() noexcept
            {
                if (t_pluginDirectDamageDepth > 0) {
                    --t_pluginDirectDamageDepth;
                }
            }
            DirectDamageScope(const DirectDamageScope&) = delete;
            DirectDamageScope& operator=(const DirectDamageScope&) = delete;
        };

        // 엔진의 근접 타격에 실어 보내는 피해 하나
        struct WeaponBlow
        {
            const RE::Actor* target;
            float damage;  // 난이도 배율을 곱하기 전
            const std::function<void(const std::function<void()>&)>& apply;
            bool landed{};
            bool blocked{};
        };
        thread_local WeaponBlow* t_blow = nullptr;

        // 그 손의 근접 무기로 엔진의 근접 타격을 줄 수 있는지. 훅이 없으면 엔진의 무기 피해가 그대로 들어가므로 쓰지 않는다.
        bool CanBlow(const RE::PlayerCharacter& player, bool offHand)
        {
            const auto* form = player.GetEquippedObject(offHand);
            const auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
            return weapon && weapon->IsMelee() && CombatHooks::ArePhysicalHitHooksInstalled() &&
                !RE::TaskQueueInterface::ShouldUseTaskQueue();
        }

        // 엔진은 소리가 붙은 폭발이 터질 때마다 카메라를 1.25초 흔든다(AE 43869가 ShakeCamera를 부름, 세기는 반경 × 0.001).
        // 우리 폭발은 연출뿐이라 폼에서 소리를 떼어 두고 같은 소리를 직접 튼다. 화면은 CameraShake만 흔든다(결정 522).
        // 주 갱신 스레드 전용.
        // 작은 폭발은 작게 낸다. 여러 발이 한꺼번에 맞으면 같은 소리는 한 번만 낸다(겹치면 대포처럼 들렸다, 결정 581).
        // gapSec가 0보다 크면 같은 폭발의 소리를 그 시간에 한 번만 낸다.
        void PlayExplosionSounds(RE::BGSExplosion& explosion, const RE::NiPoint3& at, float scale, float gapSec)
        {
            using Sounds = std::array<RE::BGSSoundDescriptorForm*, 2>;
            static std::unordered_map<RE::FormID, Sounds> taken;
            const auto [entry, first] = taken.try_emplace(explosion.GetFormID());
            if (first) {
                entry->second = { std::exchange(explosion.data.sound1, nullptr), std::exchange(explosion.data.sound2, nullptr) };
            }
            constexpr std::uint32_t kExplosionSoundFlags = 0x10;  // 엔진이 폭발 소리에 쓰는 값
            // 맞을 때마다 겹치는 작은 폭발은 더 드물게 낸다. 전기불꽃은 1초에 열 번까지 맞아 총을 쏘는 것처럼 들렸다.
            constexpr float kOnHitScale = 0.3f;
            const std::chrono::duration<float> apart(gapSec > 0.0f ? gapSec : scale < kOnHitScale ? 0.25f : 0.08f);
            static std::unordered_map<RE::FormID, std::chrono::steady_clock::time_point> last;
            const auto now = std::chrono::steady_clock::now();
            auto& before = last[explosion.GetFormID()];
            if (now - before < apart) return;
            before = now;
            const float volume = std::isfinite(scale) ? std::clamp(0.4f + 0.6f * scale, 0.5f, 1.0f) : 1.0f;
            auto* audio = RE::BSAudioManager::GetSingleton();
            for (auto* sound : entry->second) {
                RE::BSSoundHandle handle;
                if (audio && sound && audio->GetSoundHandle(handle, sound, kExplosionSoundFlags) &&
                    handle.SetPosition(at.x, at.y, at.z)) {
                    handle.SetVolume(volume);
                    handle.Play();
                }
            }
        }

        void SpawnHarmlessExplosionAt(
            RE::PlayerCharacter* player,
            const RE::NiPoint3& origin,
            RE::FormID vfxLocalId,
            const RE::NiPoint3& rotation = {},
            float scale = 1.0f,
            float lifetimeSec = 0.0f,
            float soundGapSec = 0.0f)
        {
            auto* dataHandler = RE::TESDataHandler::GetSingleton();
            auto* expl = vfxLocalId != 0 ? FormIds::Lookup<RE::BGSExplosion>(vfxLocalId) : nullptr;
            if (!player || !expl || !dataHandler) {
                return;
            }
            PlayExplosionSounds(*expl, origin, scale, soundGapSec);
            // 고정된 좌표 origin에 직접 무해 폭발 참조를 생성해 대상 이동·소실 시에도 정확한 위치에서 연출이 터지게 한다.
            const auto handle = dataHandler->CreateReferenceAtLocation(
                expl,
                origin,
                rotation,
                player->GetParentCell(),
                player->GetWorldspace(),
                nullptr,
                nullptr,
                RE::ObjectRefHandle{},
                false,
                true);
            if (!handle) {
                return;
            }
            if (auto ref = handle.get()) {
                if (auto* explRef = ref->AsExplosion()) {
                    auto& rt = explRef->GetExplosionRuntimeData();
                    if (std::isfinite(scale) && scale > 0.0f && scale != 1.0f) {
                        rt.unk138 = scale;  // AE +0x140: Explosion::Setup3D scale multiplier (0x7cfc5d)
                    }
                    if (std::isfinite(lifetimeSec) && lifetimeSec > 0.0f) {
                        rt.lifetime = lifetimeSec;
                    }
                }
            }
        }
    }

    void SkillExecution::Initialize(Core::KillTracker* killTracker, Core::StatEngine* statEngine)
    {
        g_killTracker = killTracker;
        g_statEngine = statEngine;
    }

    bool SkillExecution::IsInPluginDirectDamage() noexcept
    {
        return t_pluginDirectDamageDepth > 0;
    }

    void SkillExecution::DealWeaponHit(RE::Actor* attacker, RE::Actor* target, bool leftHand)
    {
        using Fn = void*(RE::Actor* attacker, RE::Actor* target, RE::Projectile* projectile, bool leftHand);
        // DllMain 로더 락 안에서 Address Library를 열지 않도록 함수 내부 static으로 지연 해석한다.
        static const REL::Relocation<Fn> fn{ REL::RelocationID(37673, 38627) };
        (void)fn(attacker, target, nullptr, leftHand);
    }

    bool SkillExecution::LandBlow(RE::Actor* target, RE::HitData* hit, const std::function<void()>& strike)
    {
        auto* blow = t_blow;
        if (!blow || !hit || target != blow->target || hit->flags.any(RE::HitData::Flag::kPredictDamage)) return false;
        t_blow = nullptr;  // 타격 하나에 한 번만 싣는다
        blow->landed = true;
        // 치명타와 은신 배율은 우리 피해에 들어 있지 않으므로 엔진이 알림을 띄우지 않게 한다.
        hit->totalDamage = blow->damage;
        hit->hitPosition = HitImpact::OnSkin(*target, hit->hitPosition);
        hit->flags.reset(RE::HitData::Flag::kCritical, RE::HitData::Flag::kSneakAttack);
        hit->flags.set(RE::HitData::Flag::kIgnoreCritical);
        blow->apply(strike);
        blow->blocked = hit->flags.any(RE::HitData::Flag::kBlocked);
        return true;
    }

    bool SkillExecution::IsAllyOfPlayer(const RE::PlayerCharacter* player, const RE::Actor* actor) noexcept
    {
        if (!actor || !player) {
            return true;
        }
        // The engine may clear the teammate bit before the first update or after a 3D reload.
        if (actor == player || TotemWorld::IsTotem(actor)) {
            return true;
        }
        if (actor->IsPlayerTeammate()) {
            return true;
        }
        if (actor->IsSummonedByPlayer()) {
            return true;
        }
        if (actor->IsCommandedActor() && actor->GetCommandingActor().get() == player) {
            return true;
        }
        return false;
    }

    bool SkillExecution::IsDragonActor(const RE::Actor* actor) noexcept
    {
        if (!actor) {
            return false;
        }
        const auto* race = actor->GetRace();
        if (!race) {
            return false;
        }
        static constexpr RE::FormID kActorTypeDragonKw = 0x00035D59;
        return race->HasKeywordID(kActorTypeDragonKw);
    }

    bool SkillExecution::HasLocationBossRefType(const RE::Actor* actor) noexcept
    {
        if (!actor) {
            return false;
        }
        // m-1: 바닐라 Skyrim.esm LocTypeBoss(0x000130F7) 정확 FormID 우선, 보조로 정확 EDID("Boss"/"LocTypeBoss")만 허용
        // (타 모드의 BossGuard/BossMinion 부분 문자열 오판 차단)
        constexpr RE::FormID kVanillaBossLocRefTypeId = 0x000130F7;
        auto isBossRefType = [](const RE::BGSLocationRefType* refType) noexcept -> bool {
            if (!refType) {
                return false;
            }
            if (refType->GetFormID() == kVanillaBossLocRefTypeId) {
                return true;
            }
            const auto edid = refType->GetFormEditorID();
            if (!edid) {
                return false;
            }
            const std::string_view sv(edid);
            return sv == "Boss" || sv == "LocTypeBoss";
        };
        if (const auto* extraLocRef = actor->extraList.GetByType<RE::ExtraLocationRefType>()) {
            if (isBossRefType(extraLocRef->locRefType)) {
                return true;
            }
        }
        if (auto* loc = actor->GetCurrentLocation()) {
            for (const auto& ref : loc->specialRefs) {
                if (ref.refData.refID == actor->GetFormID() && isBossRefType(ref.type)) {
                    return true;
                }
            }
        }
        return false;
    }

    bool SkillExecution::IsSlain(const RE::Actor& actor)
    {
        if (actor.IsDead()) return true;
        const auto* values = actor.AsActorValueOwner();
        const auto* state = actor.AsActorState();
        return values && state && !(values->GetActorValue(RE::ActorValue::kHealth) > 0.0f) &&
            !actor.IsEssential() && !state->IsBleedingOut();
    }

    bool SkillExecution::IsBossOrDragon(const RE::Actor* actor) noexcept
    {
        return IsDragonActor(actor) ||
               HasLocationBossRefType(actor) ||
               (actor && MapDeviceRuntime::IsActiveMapOrArenaBoss(actor->GetFormID()));
    }

    bool SkillExecution::IsHostileForFirstHitReward(RE::Actor* target, RE::Actor* player)
    {
        if (!target || !player) {
            return false;
        }
        // 결정 181: 지도 몬스터는 늘 적으로 만든 것이라 교전 전 첫 일격도 보상한다(결정 134의 "원래 적대인 대상").
        // 소환·되살림·지배는 사망 시작의 제외 판정이 따로 거른다(결정 114, 115).
        // 등록부는 FormID만 보므로, 번호가 재사용된 다른 액터를 거르게 회차 셀 안에 있는지도 본다.
        const auto* cell = target->GetParentCell();
        const bool inRunCell = cell && MapDeviceRuntime::IsActiveMapCell(cell->GetFormID());
        return (inRunCell && MapDeviceRuntime::IsActiveRunMapActor(target->GetFormID())) || target->IsHostileToActor(player);
    }

    bool SkillExecution::WasHostileOnFirstHit(RE::FormID target)
    {
        return g_killTracker && g_killTracker->GetActorRecordSnapshot(target).wasHostileOnFirstHit;
    }

    bool SkillExecution::CanDamageTarget(RE::PlayerCharacter* player, RE::Actor* target, bool isDirectHit)
    {
        if (!player || !target) {
            return false;
        }
        if (IsSlain(*target) || !target->Is3DLoaded() || target->IsDeleted() || target->IsDisabled()) {
            return false;
        }
        if (target->IsGhost() || target->IsInKillMove()) {
            return false;
        }
        if (IsAllyOfPlayer(player, target)) {
            return false;
        }
        // 결정 109, 133, 139, 148: 번지는 피해는 현재 적대 필수, 직격은 예외.
        if (!isDirectHit && !target->IsHostileToActor(player)) {
            return false;
        }
        return true;
    }

    std::vector<RE::NiPointer<RE::Actor>> SkillExecution::CollectHostileTargets(
        RE::PlayerCharacter* player,
        const RE::NiPoint3& origin,
        float radius)
    {
        std::vector<RE::NiPointer<RE::Actor>> out;
        if (!player || radius <= 0.0f) {
            return out;
        }
        auto* lists = RE::ProcessLists::GetSingleton();
        if (!lists) {
            return out;
        }
        for (const auto& handle : lists->highActorHandles) {
            auto actor = handle.get();
            if (!actor) {
                continue;
            }
            // 원이 몸에 닿으면 맞는다. 발밑의 중심만 보면 붙어 선 적과 덩치 큰 적이 빠진다(결정 537).
            if (std::abs(actor->GetPositionZ() - origin.z) > kVerticalHeightLimit ||
                ProjectileGeometry::DistanceToBody(origin, actor.get()) > radius) {
                continue;
            }
            if (!CanDamageTarget(player, actor.get(), false)) {
                continue;
            }
            out.push_back(std::move(actor));
        }
        return out;
    }

    double SkillExecution::GetDifficultyMultiplier(bool toPlayer) noexcept
    {
        constexpr std::array<const char*, 6> kSuffix{ "VE", "E", "N", "H", "VH", "L" };
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* settings = RE::GameSettingCollection::GetSingleton();
        if (!player || !settings) {
            return 1.0;
        }
        const auto diff = player->GetGameStatsData().difficulty;
        if (diff < 0 || diff >= static_cast<std::int32_t>(kSuffix.size())) {
            return 1.0;
        }
        const auto name = std::format("{}{}", toPlayer ? "fDiffMultHPToPC" : "fDiffMultHPByPC", kSuffix[static_cast<std::size_t>(diff)]);
        auto* setting = settings->GetSetting(name.c_str());
        if (!setting) {
            return 1.0;
        }
        const double val = static_cast<double>(setting->GetFloat());
        const double result = (std::isfinite(val) && val > 0.0) ? val : 1.0;
        // 난이도 배율이 바뀔 때만 한 번 남긴다(결정 53 대조용).
        static std::atomic<std::int64_t> lastLoggedByPc{ -1 };
        static std::atomic<std::int64_t> lastLoggedToPc{ -1 };
        auto& lastLogged = toPlayer ? lastLoggedToPc : lastLoggedByPc;
        const auto key = static_cast<std::int64_t>(diff) * 1'000'000 + std::llround(result * 10'000.0);
        if (lastLogged.exchange(key, std::memory_order_relaxed) != key) {
            SKSE::log::info("SkillExecution: difficulty {} {} = {:.4f}.", diff, name, result);
        }
        return result;
    }

    void SkillExecution::SpawnHarmlessVfx(
        const RE::NiPoint3& origin,
        RE::FormID vfxExplosionLocalId,
        const RE::NiPoint3& rotation,
        float scale,
        float lifetimeSec,
        float soundGapSec)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded() || player->IsDead()) {
            return;
        }
        SpawnHarmlessExplosionAt(player, origin, vfxExplosionLocalId, rotation, scale, lifetimeSec, soundGapSec);
    }

    void SkillExecution::SpawnAreaVfx(const RE::NiPoint3& origin, RE::FormID vfxExplosionLocalId, float radius, float soundGapSec)
    {
        if (!vfxExplosionLocalId) return;
        // 모델이 배율 1에서 덮는 반경. 예: 서리 화살침 얼음 덩이 80 → 약 0.27배.
        const float modelRadius = vfxExplosionLocalId == FormIds::kVfxFireBurst ? 170.0f :
            vfxExplosionLocalId == FormIds::kVfxIceNova ? 300.0f :
            vfxExplosionLocalId == FormIds::kVfxShockNova ? 220.0f : 240.0f;
        const float scale = std::isfinite(radius) && radius > 0.0f ? std::clamp(radius / modelRadius, 0.25f, 1.80f) : 1.0f;
        SpawnHarmlessVfx(origin, vfxExplosionLocalId, {}, scale, vfxExplosionLocalId == FormIds::kVfxShockNova ? 0.80f : 1.15f, soundGapSec);
    }

    void SkillExecution::LoseLinkedLife(RE::Actor* target, double lossSkyrim)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !std::isfinite(lossSkyrim) || lossSkyrim <= 0.0 ||
            !CanDamageTarget(player, target, false) || MapDeviceRuntime::IsUninstallCleanupActive()) return;
        const auto id = target->GetFormID();
        const auto* base = target->GetActorBase();
        const auto* av = target->AsActorValueOwner();
        const double before = av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0;
        if (!base || base->IsInvulnerable() || !(before > 0.0)) return;
        const auto generation = CombatHooks::CombatGeneration();
        const double difficulty = GetDifficultyMultiplier(false);
        double raw = lossSkyrim / difficulty;
        if (MapDeviceRuntime::IsActiveArena4Boss(id))
            raw = MapDeviceRuntime::FilterArena4BossIncomingDamage(target, raw, difficulty, generation);
        if (!(raw > 0.0) || raw > std::numeric_limits<float>::max() || generation != CombatHooks::CombatGeneration()) return;
        NativeAttackRuntime::NoteOtherDamage(id, true);
        if (g_killTracker) g_killTracker->RecordFirstHitHostility(id, IsHostileForFirstHitReward(target, player), true);
        {
            const DirectDamageScope scope;
            const Core::KillTracker::DirectHitScope contribution(g_killTracker, id);
            (void)target->DoDamage(static_cast<float>(raw), player, false);
        }
        const double lost = before - av->GetActorValue(RE::ActorValue::kHealth);
        if (g_killTracker && lost > 0 && generation == CombatHooks::CombatGeneration())
            g_killTracker->ConfirmDamageContribution(id, lost);
    }

    bool SkillExecution::DealDirectSkillDamage(
        RE::Actor* target,
        double rawSkyrimDamage,
        Core::DamageType dominantType,
        bool isDirectHit,
        bool bypassesMonsterEs,
        bool isDamageOverTime,
        std::optional<double> physicalHitFraction,
        const Core::DamagePacket* hitTypes,
        const Core::DamageTypeValues* skillPenetrationPct,
        const Core::StatSnapshot* attackSnapshot, bool sendHitReaction, double* damageDealtBeforeDifficulty, Origin origin,
        std::optional<double> holyflameDotFraction, double* physicalDealtBeforeDifficulty, RE::Actor* totemActor)
    {
        if (damageDealtBeforeDifficulty) *damageDealtBeforeDifficulty = 0.0;
        if (physicalDealtBeforeDifficulty) *physicalDealtBeforeDifficulty = 0.0;
        const auto generation = CombatHooks::CombatGeneration();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead() || !CanDamageTarget(player, target, isDirectHit)) {
            return false;
        }
        if (!std::isfinite(rawSkyrimDamage) || rawSkyrimDamage <= 0.0) {
            return false;
        }

        const auto targetId = target->GetFormID();
        NativeAttackRuntime::NoteOtherDamage(targetId, isDamageOverTime);
        const auto current = !attackSnapshot && g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto* snap = attackSnapshot ? attackSnapshot : current.get();
        if (!hitTypes && snap && snap->passiveAilments.dealOnlyFire && dominantType != Core::DamageType::Fire) {
            return false;
        }
        const double physicalFraction = physicalHitFraction.value_or(dominantType == Core::DamageType::Physical ? 1.0 : 0.0);
        const double shockMultiplier = AilmentRuntime::ShockDamageMultiplier(targetId);
        const double beforeArmourBreak = rawSkyrimDamage * shockMultiplier;
        double scaledDmg = snap && snap->poe2Passives ? beforeArmourBreak : CombatHooks::DamageWithEnemyArmourBreak(
            target, beforeArmourBreak, physicalFraction, isDamageOverTime);
        // 검수 m2: 헤드헌터 등 레어 대상 추가 피해를 주문/투사체/노바/전령 폭발에도 동일 적용
        if (snap && snap->incDamageVsRarePct > 0.0) {
            if (const auto prof = MonsterRuntime::GetProfileCopy(targetId);
                prof && prof->rarity == Core::MonsterRarity::Rare) {
                scaledDmg *= (1.0 + snap->incDamageVsRarePct / 100.0);
            }
        }
        // 결정 53: 우리 스킬 피해도 스카이림 난이도 배율을 그대로 받는다. Actor::DoDamage(37335)는 셋째 인자가 참이어도
        // 배율이 1보다 작으면 곱하고 1 이상일 때만 건너뛰므로(2026-11-23 디컴파일), 거짓으로 불러 늘 곱하게 하고
        // 엔진이 곱할 배율을 결투장 하한 같은 우리 계산에 그대로 넘긴다.
        const double engineDiffMult = GetDifficultyMultiplier(false);
        const auto hitRes = MonsterRuntime::ApplyPlayerHitToMonster(
            targetId, scaledDmg, dominantType, bypassesMonsterEs, target, engineDiffMult,
            std::nullopt, hitTypes, isDamageOverTime, attackSnapshot != nullptr, snap, skillPenetrationPct, attackSnapshot != nullptr, shockMultiplier, holyflameDotFraction);
        if (!hitRes.hadAnyImpact) {
            return false;
        }
        // 결정 185: 실제 타격만 적 ES 표시의 마지막 교전 적으로 기록한다(CanDamageTarget이 아군을 이미 걸렀음).
        if (!isDamageOverTime) {
            MonsterRuntime::NoteEngagedEnemy(targetId, MonsterRuntime::EngagementSource::PlayerSkill);
        }

        // 결정 113, 134, 140 + C-15: 피격 직전 적대 선기록 → 실제 피해 실행 → 0 감소(무적 등)면 기여 확정 생략!
        const bool wasHostile = g_killTracker && IsHostileForFirstHitReward(target, player);
        auto* av = target->AsActorValueOwner();
        const auto health = [&] { return av ? static_cast<double>(av->GetActorValue(RE::ActorValue::kHealth)) : 0.0; };
        double hpBefore = health(), hpAfter = hpBefore;
        const bool targetAlive = !target->IsDead() && (!av || hpBefore > 0.0);
        if (!targetAlive) {
            return false;
        }
        if (g_killTracker) {
            g_killTracker->RecordFirstHitHostility(targetId, wasHostile, targetAlive);
        }

        const bool blow = origin == Origin::MainHandBlow || origin == Origin::OffHandBlow;
        const bool secondary = blow || origin == Origin::SecondaryAttack;
        const std::function<void(const std::function<void()>&)> apply = [&](const std::function<void()>& strike) {
            const DirectDamageScope scope;
            const Core::KillTracker::DirectHitScope contribution(g_killTracker, targetId);
            const BloodLossRuntime::Observation bloodLoss(target, origin != Origin::Totem && snap && snap->passiveAilments.choiceRules ?
                BloodLossRuntime::Damage{ hitRes, isDamageOverTime, generation } : BloodLossRuntime::Damage{});
            // The weapon's enchantment may already have hurt the target inside the engine's melee hit.
            hpBefore = health();
            // The death callback may run inside the engine call. Capture post-defence, pre-HP-cap
            // damage with difficulty, but never replay weapon-hit procs for a secondary.
            if (secondary && !isDamageOverTime && hpBefore > 0.0 && hitRes.remainingHealthDamage > 0.0 &&
                snap && snap->passiveAilments.choiceRules) {
                NativeAttackRuntime::NoteSecondaryAttack(targetId, hpBefore, hitRes.remainingHealthDamage * engineDiffMult);
            }
            strike();
            hpAfter = health();
        };
        const float engineDamage = hitRes.remainingHealthDamage > 0.0 ? static_cast<float>(hitRes.EngineDamage()) : 0.0f;
        bool landed = false;
        if (blow && CanBlow(*player, origin == Origin::OffHandBlow)) {
            WeaponBlow weapon{ target, engineDamage, apply };
            auto* outer = std::exchange(t_blow, &weapon);
            DealWeaponHit(player, target, origin == Origin::OffHandBlow);
            t_blow = outer;
            landed = weapon.landed;
            // 엔진은 막은 타격에도 적힌 피해를 그대로 준다. 막기를 바꾸는 모드가 0으로 만들면 평타처럼 막힌 것으로 둔다.
            if (landed && weapon.blocked && hpAfter >= hpBefore) {
                HitImpact::NoteBlocked();
                // 보호막이 다 받아 낸 타격은 엔진에 줄 피해가 없었을 뿐이므로 맞은 것으로 둔다.
                if (engineDamage > 0.0f) {
                    MonsterRuntime::ReturnHit(target, hitRes, generation);
                    return false;
                }
            }
        }

        double actualHpLoss = 0.0;
        if (hitRes.remainingHealthDamage > 0.0) {
            // The engine refuses a melee hit on a target outside the player's combat group.
            // A zero-life totem acts at its last position with no live actor. Do not turn
            // those delayed kills into player kills by substituting the player.
            if (!landed && !target->IsDead())
                apply([&] { (void)target->DoDamage(engineDamage, origin == Origin::Totem ? totemActor : player, false); });
            actualHpLoss = std::max(0.0, hpBefore - hpAfter);
            if (target->IsDead() && actualHpLoss <= 0.0) {
                actualHpLoss = hitRes.remainingHealthDamage;
            }
        }

        const double confirmedLoss = std::max(hitRes.absorbedByEs, actualHpLoss);
        // Totems and detached companions share this route. Neither can award a player-hit proc.
        if (origin == Origin::Totem && confirmedLoss > 0.0 && !isDamageOverTime)
            DaggerSkillRuntime::OnIndirectHit(generation);
        const double hitLoss = hitRes.HitLoss(actualHpLoss, engineDiffMult);
        // 사망 통지가 DoDamage 안에서 먼저 오더라도 그 공격이 실제로 줄인 생명력만 공유한다.
        if (origin != Origin::Totem && hitRes.ChaosDealt() > 0 && WarcryRuntime::IsLinkActive(generation)) {
            const double observed = std::clamp(hpBefore - hpAfter, 0.0, std::max(0.0, hpBefore));
            WarcryRuntime::OnChaosDamage(target, hitRes.ChaosLoss(observed, engineDiffMult), generation);
        }
        if (damageDealtBeforeDifficulty) {
            *damageDealtBeforeDifficulty = hitRes.absorbedByEs + hitLoss / engineDiffMult;
        }
        if (physicalDealtBeforeDifficulty) {
            *physicalDealtBeforeDifficulty = hitRes.physicalAbsorbedByEs + (hitRes.remainingHealthDamage > 0.0 ?
                hitRes.physicalHealthDamage * (hitLoss / engineDiffMult) / hitRes.remainingHealthDamage : 0.0);
        }
        if (g_killTracker && confirmedLoss > 0.0) {
            g_killTracker->ConfirmDamageContribution(targetId, confirmedLoss);
        }
        // 결정 236~238: 실제로 들어간 타격(지속 피해 틱 제외)의 적대 전환·적중 이벤트·움찔은 주 갱신에서
        if (confirmedLoss > 0.0 && !isDamageOverTime && sendHitReaction) {
            HitReaction::OnSkillHit(target, hitRes.absorbedByEs + hitLoss, totemActor, landed, secondary);
        }
        if (confirmedLoss > 0.0 && !isDamageOverTime) {
            const bool contact = sendHitReaction && secondary;
            HitImpact::Strike(*target, { .lost = hitRes.absorbedByEs + hitLoss, .type = dominantType,
                .physical = contact || physicalFraction >= Core::kFleshShare, .blood = actualHpLoss > 0.0, .weapon = contact, .landed = landed, .from = totemActor });
            BodyLook::Hit(target, dominantType);
        }
        return confirmedLoss > 0.0;
    }

    bool DealSpellHit(RE::Actor* target, const AilmentRuntime::SpellHit& hit,
        Core::DamageType dominantType, bool isDirectHit, const Core::TargetAilmentHitDamage& targetHit)
    {
        dominantType = hit.resolvedDominantType.value_or(dominantType);
        auto damage = hit.poeDamage;
        auto ailmentDamage = hit.poeDamage;
        double skyrimDamage = hit.skyrimDamage;
        const auto generation = CombatHooks::CombatGeneration();
        const auto life = PassiveRuntime::TargetLife(target, targetHit.NeedsOpening(hit.targetCritical.openingPct));
        if (ResolveTargetAilmentHit(target, damage, targetHit, ailmentDamage, hit.targetCritical, &life)) {
            skyrimDamage = damage.TotalAverage() * hit.skyrimDamagePerPoe;
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            dominantType = static_cast<Core::DamageType>(strongest - damage.byType.begin());
        }
        const auto snapshot = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const double leechPct = snapshot && snapshot->poe2Passives ? snapshot->passiveAilments.spellLifeLeechPct : 0.0;
        const bool reportsDamage = leechPct > 0.0 || (snapshot && snapshot->poe2Passives && snapshot->passiveAilments.armourBreakHitPct > 0.0);
        double dealt = 0.0;
        if (!SkillExecution::DealDirectSkillDamage(
                target, skyrimDamage, dominantType, isDirectHit, false,
                false, Core::PhysicalDamageFraction(damage), &damage, &damage.skillPenetrationPct, nullptr, true,
                reportsDamage ? &dealt : nullptr)) {
            return false;
        }
        if (reportsDamage && skyrimDamage > 0.0) {
            const double dealtPoe = damage.TotalAverage() * hit.projectileHitFactor * dealt / skyrimDamage;
            ailmentDamage.skillAilments.damageDealtPoe = dealtPoe;
            PassiveRuntime::RecordLifeLeech(*snapshot, dealtPoe * leechPct / 100.0);
        }
        if (snapshot) {
            MonsterRuntime::TryApplySpellImpale(target, *snapshot, skyrimDamage * Core::PhysicalDamageFraction(damage));
        }
        PassiveRuntime::RecordHit({ target, hit.isCrit, false, snapshot.get(), generation, Core::IsOpening(life) ? targetHit.openingLife : 0.0 });
        // DoDamage can emit TESDeathEvent synchronously. The listener reads the
        // result in its queued work, after this confirmed hit has been recorded.
        (void)AilmentRuntime::ApplyPlayerHitAilments(target, ailmentDamage, hit.isCrit, AilmentRuntime::HitKind::Spell,
            hit.igniteChancePct, hit.starforgeShock, true, life);
        if (hit.isCrit) {
            // P4b-3: 세대 1 주문의 치명타는 치명타 시 시전 에너지를 만든다(MetaRuntime은 세대 1에서만 처리).
            MetaRuntime::ReportCrit(target, ailmentDamage.TotalAverage(), false);
        }
        return true;
    }

    bool AilmentRuntime::DealSpellHit(
        RE::Actor* target, const SpellHit& hit, Core::DamageType dominantType, bool isDirectHit)
    {
        return Runtime::DealSpellHit(target, hit, dominantType, isDirectHit, {});
    }

    namespace
    {
        std::size_t ExecuteAreaDamage(
            const RE::NiPoint3& origin,
            float radius,
            double skyrimDamage,
            RE::FormID vfxExplosionLocalId,
            Core::DamageType dominantType,
            const AilmentRuntime::SpellHit* spellHit, const Core::TargetAilmentHitDamage& targetHit,
            const Core::TargetCriticalBonus& critical = {}, double openingExtra = 0.0, double openingLife = 0.0,
            const Core::DamageTypeValues* penetration = nullptr, const Core::StatSnapshot* attack = nullptr,
            const SkillExecution::AreaHitCallback& onHit = {}, const Core::DamagePacket* types = nullptr,
            const Core::MeleeDistanceDamage* distance = nullptr, double closeCombatPct = 0.0)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded() || player->IsDead()) {
                return 0;
            }

            // 무해 시각·음향 EXPL 연출은 피해가 0이어도 제공한다.
            SpawnHarmlessExplosionAt(player, origin, vfxExplosionLocalId);
            const bool canGainTargetDamage = spellHit && (targetHit.HasModifiers() ||
                std::ranges::any_of(spellHit->poeDamage.targetAilmentExtra, [](const auto& range) { return range.max > 0.0; }));
            if (!std::isfinite(skyrimDamage) || (skyrimDamage <= 0.0 && openingExtra <= 0.0 && !canGainTargetDamage && !distance) || radius <= 0.0f) {
                return 0;
            }

            const auto targets = SkillExecution::CollectHostileTargets(player, origin, radius);
            std::size_t hitCount = 0;
            const auto generation = CombatHooks::CombatGeneration();
            const bool checkOpening = openingExtra != 0.0 || openingLife > 0.0 || critical.openingPct != 0.0 || onHit ||
                (distance && distance->normal != distance->opening);
            for (const auto& victim : targets) {
                if (spellHit) {
                    if (DealSpellHit(victim.get(), *spellHit, dominantType, false, targetHit)) ++hitCount;
                    continue;
                }
                const auto life = checkOpening ? PassiveRuntime::TargetLife(victim.get(), true) : Core::PassiveFlags{};
                const bool opening = Core::IsOpening(life);
                double beforeCrit = skyrimDamage + (opening ? openingExtra : 0.0);
                const double metres = distance || closeCombatPct > 0.0 ?
                    player->GetPosition().GetDistance(victim->GetPosition()) / (10.0 * Core::kPoe2ToSkyrimDistanceScale) : 0.0;
                std::optional<Core::DamagePacket> split;
                if (types) {
                    split = *types;
                    if (distance && distance->Apply(*split, metres, opening))
                        beforeCrit = split->TotalAverage();
                    if (!(split->TotalAverage() > 0.0)) split.reset();
                }
                const double damage = beforeCrit * Core::CloseCombatFactor(closeCombatPct, metres) *
                    TargetCriticalFactor(victim.get(), critical, checkOpening ? &life : nullptr);
                if (split) {
                    const double total = split->TotalAverage();
                    for (auto& range : split->byType) { range.min *= damage / total; range.max *= damage / total; }
                }
                if (SkillExecution::DealDirectSkillDamage(victim.get(), damage, dominantType, false, false,
                        false, split ? std::optional{ Core::PhysicalDamageFraction(*split) } : std::nullopt, split ? &*split : nullptr, penetration, attack)) {
                    if (opening) PassiveRuntime::QueueInstantRecovery(openingLife, 0.0, generation);
                    if (onHit) onHit(victim.get(), life);
                    ++hitCount;
                }
            }
            return hitCount;
        }
    }

    std::size_t SkillExecution::ExecuteAoESpell(
        const RE::NiPoint3& origin,
        float radius,
        double skyrimDamage,
        RE::FormID vfxExplosionLocalId,
        Core::DamageType dominantType, const Core::TargetCriticalBonus& critical, double openingExtra, double openingLife,
        const Core::DamageTypeValues* penetration, const Core::StatSnapshot* attack, const AreaHitCallback& onHit,
        const Core::DamagePacket* types, const Core::MeleeDistanceDamage* distance, double closeCombatPct)
    {
        return ExecuteAreaDamage(origin, radius, skyrimDamage, vfxExplosionLocalId, dominantType, nullptr, {}, critical, openingExtra, openingLife,
            penetration, attack, onHit, types, distance, closeCombatPct);
    }

    std::size_t AilmentRuntime::ExecuteSpellNova(
        const RE::NiPoint3& origin, float radius, const SpellHit& hit,
        RE::FormID vfxId, Core::DamageType dominantType)
    {
        return ExecuteAreaDamage(origin, radius, hit.skyrimDamage, vfxId, dominantType, &hit, {});
    }

    std::size_t ExecuteSpellNova(const RE::NiPoint3& origin, float radius, const AilmentRuntime::SpellHit& hit,
        RE::FormID vfxId, Core::DamageType dominantType, const Core::TargetAilmentHitDamage& targetHit)
    {
        return ExecuteAreaDamage(origin, radius, hit.skyrimDamage, vfxId, dominantType, &hit, targetHit);
    }
}
