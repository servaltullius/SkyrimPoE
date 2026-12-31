#include "PCH.h"
#include "runtime/RallyRuntime.h"

#include "core/Config.h"
#include "core/DamageConversion.h"
#include "core/GemForms.h"
#include "core/Gen1SpellDelivery.h"
#include "core/GrantedSkills.h"
#include "core/PowerSkills.h"
#include "core/BuffShow.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CrushRuntime.h"
#include "runtime/FieldScene.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/ModState.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SkillCues.h"
#include "runtime/SkillMotion.h"
#include "runtime/SoundEffects.h"
#include "runtime/WarcryRuntime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <numbers>
#include <random>
#include <utility>
#include <vector>

namespace SkyrimPoE::Runtime::RallyRuntime
{
    namespace
    {
        using Serial = std::uint64_t;
        using Stats = Core::StatSnapshot;
        using Actor = RE::Actor;
        using Player = RE::PlayerCharacter;
        using Point = RE::NiPoint3;
        using Type = Core::DamageType;

        const Core::DataPack* g_pack{};
        const Core::Config* g_config{};
        Core::StatEngine* g_engine{};
        std::atomic<Serial> g_epoch{ 1 };
        std::mutex g_lock;

        struct Cast
        {
            Core::RallySkill skill;
            Serial instance{};
            std::uint8_t index{};
            bool Matches(const Stats& stats) const
            {
                if (!instance || index >= stats.slotStats.size() || stats.gemGeneration != 1) return false;
                const auto& s = stats.slotStats[index];
                const auto id = skill.Ancestral() ? Core::kAncestralCryId : Core::kIntimidateId;
                return s.gemInstanceId == instance && s.gemId == id &&
                    (!g_config->enforceGemRequirements || s.requirementMet);
            }
        };

        struct UseRecord
        {
            Serial action{};
            Cast intimidate, ancestor;
            Core::RallyAction budget;
            double expires{};
        };

        struct Pulse
        {
            Cast cast;
            Point center;
            bool eruption{};
        };

        struct Meteor
        {
            Cast cast;
            Point start{}, end{};
            double left{};
            Serial visual{};
        };

        struct State
        {
            FieldScene scene;
            Cast intimidate, ancestor;
            double remaining{}, cooldown{};
            unsigned uses{};
            Point last{};
            Core::RallySteps steps;
            // Keep earlier empowered strikes alive across overlapping hand contacts.
            std::array<UseRecord, 64> attacks{};
            std::vector<Pulse> pending;
            std::vector<Meteor> meteors;
        };
        State g_state;
        Serial g_sequence{};
        std::atomic<bool> g_busy{};

        Serial ClearLocked()
        {
            const auto instance = g_state.ancestor.instance;
            g_state = {};
            g_busy.store(false);
            ++g_epoch;
            return instance;
        }

        bool Visible(Point from, Point to)
        {
            auto* player = Player::GetSingleton();
            if (!player || !player->GetParentCell() || !player->GetParentCell()->GetbhkWorld()) return false;
            from.z += 42;
            to.z += 42;
            const auto delta = to - from;
            const auto length = delta.Length();
            return std::isfinite(length) && (length <= 1 ||
                ProjectileRuntime::WallDistance(player, from, delta / length, length) >= length);
        }

        double Roll()
        {
            static thread_local std::mt19937_64 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>{ 0, 1 }(rng);
        }

        unsigned Power(Actor* actor)
        {
            const auto profile = MonsterRuntime::GetProfileCopy(actor->GetFormID());
            return Core::MonsterPower(profile ? profile->rarity : Core::MonsterRarity::Normal,
                SkillExecution::IsBossOrDragon(actor));
        }

        // These are triggered attacks, never another empowered attack or a source
        // of recursive eruptions. Never call the damage hook while holding g_lock.
        void Burst(const Pulse& pulse, const FieldScene& scene, Serial epoch)
        {
            const auto snap = g_engine->GetSnapshot();
            const auto& cast = pulse.cast;
            if (g_epoch.load() != epoch || !snap || !cast.Matches(*snap) || FieldScene::Current() != scene) return;
            const auto& skill = cast.skill;
            const bool mortar = pulse.eruption;
            const auto& slot = snap->slotStats[cast.index];
            const auto radius = static_cast<float>(mortar ? skill.mortarRadius : skill.waveRadius);
            const auto strength = mortar ? skill.mortarAttack : skill.waveAttack;
            if (skill.Ancestral()) ModelEffects::Play(ModelEffects::kSnapFire, pulse.center, radius / ModelEffects::kModelRadius, 1.0f);
            else ModelEffects::Play(ModelEffects::kShockRing, pulse.center, radius / ModelEffects::kModelRadius, Core::kShockRingSec);
            SoundEffects::Play(skill.Ancestral() ? Core::SoundCue::FireBurst : Core::SoundCue::GroundBreak, pulse.center);
            auto attack = Core::RollGrantedAttack(strength * slot.supportAreaDamageMult, *snap, Roll(), Roll());
            if (skill.Ancestral()) Core::ConvertCombust(attack.base, 0, 0);
            const auto extra = WarcryRuntime::TakeAttack(false, scene.generation);
            for (const auto& actor : scene.Collect(pulse.center, radius)) {
                auto* target = actor.get();
                if (g_epoch.load() != epoch || scene.generation != CombatHooks::CombatGeneration()) return;
                if (!scene.Eligible(target) || !Visible(pulse.center, target->GetPosition())) continue;
                const auto life = PassiveRuntime::TargetLife(target);
                const auto result = ResolveNativeHit(target, attack.base, *snap, {
                    .attack = true, .melee = !mortar, .projectile = mortar, .area = true,
                    .triggered = true, .supportDamage = slot.supportDamage, .warcry = extra
                }, false, snap->mainHandMace, slot.dealNoElemental || snap->dealNoElemental,
                    slot.dealNoChaos || snap->passiveAilments.dealOnlyFire,
                    attack.critical ? snap->grantedTargetCritical : Core::TargetCriticalBonus{});
                const auto& damage = result.hit;
                const double poe = damage.TotalAverage();
                const double amount = Core::ConvertOffenseHit(poe, snap->exileLevel, *g_pack, *g_config);
                if (!(poe > 0 && amount > 0 && std::isfinite(amount))) continue;
                const auto it = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
                const auto type = static_cast<Type>(it - damage.byType.begin());
                const auto* pen = slot.elementalPenetration ? &slot.penetrationPct : nullptr;
                double dealt{}, physical{};
                if (!SkillExecution::DealDirectSkillDamage(target, amount, type, false, false, false,
                        Core::PhysicalDamageFraction(damage), &damage, pen, snap.get(), !mortar, &dealt,
                        SkillExecution::Origin::SecondaryAttack, std::nullopt, &physical) || epoch != g_epoch.load()) continue;
                PassiveRuntime::RecordHit({ target, attack.critical, true, snap.get(), scene.generation, result.openingLife });
                if (!mortar) PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, scene.generation);
                PassiveRuntime::RecordAttackRecovery(*snap, Core::AttackHand::Main, physical * poe / amount, scene.generation);
                Core::SkillAilmentModifiers mods;
                mods.projectile = mortar;
                mods.hand = Core::AttackHand::Main;
                mods.rageMeleeHit = !mortar;
                mods.rageSupport = mortar ? 0.0 : slot.supportDamage.rageMeleeHit;
                mods.twoHandMelee = !mortar && snap->twoHandMelee;
                mods.damageDealtPoe = dealt * poe / amount;
                mods.cannotPoison = slot.dealNoChaos;
                mods.poisonChancePct = slot.supportPoisonChancePct;
                mods.heavyStunCharges = slot.supportHeavyStunCharges;
                mods.stunBuildupMorePct = skill.waveStunMore;
                (void)AilmentRuntime::ApplyPlayerHitAilments(target, result.ailments, attack.critical,
                    AilmentRuntime::HitKind::Attack, slot.igniteChancePct, snap->starforgeShock, 0, 0, 0,
                    false, 0, mods, pen, true, life, scene.generation, snap);
                if (attack.critical) {
                    if (Core::HasElementalHitDamage(damage)) CombatHooks::NotifyPlayerElementalCrit();
                    MetaRuntime::ReportCrit(target, poe, false);
                }
            }
        }

        constexpr double kFlight = 0.36;
        void Scatter(const Pulse& pulse, std::vector<Meteor>& batch)
        {
            const auto& skill = pulse.cast.skill;
            auto* player = Player::GetSingleton();
            const auto turn = std::numbers::pi * 2;
            const auto start = Roll();
            for (unsigned i = 0; i < skill.projectiles; ++i) {
                const auto angle = turn * (start + static_cast<double>(i) / skill.projectiles);
                const auto radius = std::lerp(skill.minimum, skill.maximum, Roll());
                Point to = pulse.center + Point{ static_cast<float>(std::cos(angle) * radius),
                    static_cast<float>(std::sin(angle) * radius), 0 };
                to.z = ProjectileRuntime::GroundZ(player, to);
                if (!std::isfinite(to.z) || std::abs(to.z - pulse.center.z) > 96 || !Visible(pulse.center, to)) continue;
                static Serial visual{};  // 갱신 스레드에서만 쓴다
                batch.push_back({ pulse.cast, pulse.center + Point{ 0, 0, 38 }, to, kFlight, ++visual });
            }
        }
    }

    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config, Core::SkillSystem*)
    {
        g_pack = pack;
        g_config = config;
        g_engine = engine;
        Reset();
    }

    void Reset()
    {
        Serial end{};
        {
            std::scoped_lock lock(g_lock);
            end = ClearLocked();
        }
        if (end) PassiveRuntime::EndGloryEffect(end);
    }

    bool CanBypassCooldown(const Stats& stats, std::uint8_t index)
    {
        return stats.gemGeneration == 1 && index < stats.slotStats.size() &&
            stats.slotStats[index].gemId == Core::kIntimidateId &&
            PassiveRuntime::ReadTotemResources(CombatHooks::CombatGeneration()).endurance > 0;
    }

    bool AncestralActive(Serial generation)
    {
        if (!g_busy.load()) return false;
        std::scoped_lock lock(g_lock);
        return generation == g_state.scene.generation && g_state.remaining > 0;
    }

    std::string WhyNotReady(std::uint8_t index, const Stats& stats)
    {
        if (!g_engine || !g_config || !g_pack || g_pack->Generation() != 1 || !ModState::AllowsGameplay() ||
            stats.gemGeneration != 1 || !stats.passiveAilments.choiceRules || index >= stats.slotStats.size() ||
            MapDeviceRuntime::IsUninstallCleanupActive() || MapDeviceRuntime::IsDeathEscapeInFlight())
            return POE_MOD_TITLE ": 지금은 함성을 사용할 수 없습니다.";
        const auto& s = stats.slotStats[index];
        if (!s.gemInstanceId || (s.gemId != Core::kIntimidateId && s.gemId != Core::kAncestralCryId) ||
            !Core::GemForms::AllowsExecution(1, s.gemId) || (g_config->enforceGemRequirements && !s.requirementMet))
            return POE_MOD_TITLE ": 함성 젬을 확인하세요.";
        if (s.gemId == Core::kAncestralCryId) {
            if (AncestralActive(CombatHooks::CombatGeneration())) return POE_MOD_TITLE ": 이미 선대의 함성 효과가 적용 중입니다.";
            if (!(s.gloryCost > 0) || PassiveRuntime::GloryForSkill(s.gemInstanceId) < s.gloryCost)
                return POE_MOD_TITLE ": 적을 점화해 영광을 모으세요.";
        }
        return {};
    }

    std::string Use(std::uint8_t index, const Stats& stats, bool bypassCooldown)
    {
        if (auto reason = WhyNotReady(index, stats); !reason.empty()) return reason;
        const auto scene = FieldScene::Current();
        const auto epoch = g_epoch.load();
        const auto snapshot = g_engine->GetSnapshot();
        if (!scene || snapshot.get() != &stats) return POE_MOD_TITLE ": 함성 사용 조건이 바뀌었습니다.";
        const auto& slot = stats.slotStats[index];
        const auto saved = SaveLoad::GetStateCopy();
        const auto& item = saved.slots[index];
        if (!item.occupied || item.gem.instanceId != slot.gemInstanceId || item.gem.gemId != slot.gemId)
            return POE_MOD_TITLE ": 장착한 함성 젬이 바뀌었습니다.";
        const auto* def = g_pack->FindGem(slot.gemId, 1, stats.SkillQuality(item.gem.quality));
        auto data = def ? Core::RallySkill::Read(*def, slot.level) : std::optional<Core::RallySkill>{};
        if (!data) return POE_MOD_TITLE ": 함성 젬의 수치를 읽을 수 없습니다.";
        auto& skill = *data;
        skill.cry.duration *= stats.skillDurationMultiplier * slot.supportDamage.durationMult;
        skill.cry.radius *= slot.areaMult;
        skill.waveRadius *= slot.areaMult;
        skill.mortarRadius *= slot.areaMult;
        if (!(skill.cry.duration > 0 && skill.cry.radius > 0) || !std::isfinite(skill.cry.duration + skill.cry.radius))
            return POE_MOD_TITLE ": 함성 범위와 지속 시간을 확인할 수 없습니다.";
        const auto at = Player::GetSingleton()->GetPosition();
        auto targets = scene->Collect(at, skill.cry.radius);
        unsigned power{};
        for (const auto& actor : targets) power += Power(actor.get());
        const auto generation = scene->generation;
        const auto available = PassiveRuntime::ReadTotemResources(generation).endurance;
        if (g_epoch.load() != epoch || FieldScene::Current() != scene)
            return POE_MOD_TITLE ": 함성이 취소되었습니다.";
        unsigned consumed{};
        if (skill.Ancestral()) {
            if (bypassCooldown || !PassiveRuntime::SpendGlory(stats, slot.gemInstanceId, generation, true))
                return POE_MOD_TITLE ": 영광이 부족합니다.";
            if (available && PassiveRuntime::SpendTotemCharges(stats, available, 0, generation)) consumed = available;
        } else if (bypassCooldown && (!available || !PassiveRuntime::SpendTotemCharges(stats, 1, 0, generation))) {
            return POE_MOD_TITLE ": 인내 충전이 부족합니다.";
        }
        Serial end{};
        bool published{};
        {
            std::scoped_lock lock(g_lock);
            if (epoch == g_epoch.load() && generation == CombatHooks::CombatGeneration()) {
                if (g_state.scene != *scene) {
                    end = ClearLocked();
                    g_state.scene = *scene;
                }
                const Cast cast{ skill, slot.gemInstanceId, index };
                if (skill.Ancestral()) {
                    g_state.ancestor = cast;
                    g_state.remaining = skill.Duration(consumed);
                    g_state.last = at;
                    g_state.steps = {};
                    g_state.cooldown = 0;
                } else {
                    g_state.intimidate = cast;
                    g_state.uses = skill.cry.EmpowerCount(power);
                }
                published = true;
                g_busy.store(true);
            }
        }
        if (end && (!skill.Ancestral() || end != slot.gemInstanceId)) PassiveRuntime::EndGloryEffect(end);
        if (!published) {
            if (skill.Ancestral()) PassiveRuntime::EndGloryEffect(slot.gemInstanceId);
            return POE_MOD_TITLE ": 전투가 종료되었습니다.";
        }
        auto debuffs = stats.passiveAilments;
        debuffs.intimidateWhenHitSeconds = skill.cry.duration;
        for (const auto& actor : targets) {
            if (!scene->Eligible(actor.get()) || generation != CombatHooks::CombatGeneration()) continue;
            if (!skill.Ancestral()) AilmentRuntime::IntimidateWhenHit(actor.get(), debuffs, generation);
        }
        std::vector<RE::ActorHandle> thrown;
        if (skill.Ancestral())
            for (const auto& actor : targets) thrown.push_back(actor->GetHandle());
        constexpr double kCrySec = 0.9;
        SkillMotion::Play(Core::SkillMotion::Cry, kCrySec, Core::kCryDrawn);
        // The burst comes with the shout. At the key press the arm is still on its way up.
        SkillMotion::Later(Core::ContactSec(kCrySec, Core::kCryContact, Core::kCryDrawn),
            [scene = *scene, thrown = std::move(thrown), radius = skill.cry.radius, ancestral = skill.Ancestral()] {
                auto* player = Player::GetSingleton();
                if (FieldScene::Current() != scene || !ModState::AllowsGameplay() || player->IsDead()) return;
                const auto from = player->GetPosition();
                for (const auto& handle : thrown) {
                    const auto actor = handle.get();
                    if (!scene.Eligible(actor.get()) || actor->IsInRagdollState() || SkillExecution::IsBossOrDragon(actor.get())) continue;
                    if (auto* process = actor->GetActorRuntimeData().currentProcess)
                        process->KnockExplosion(actor.get(), from, static_cast<float>(Core::kGen1KnockbackBaseMagnitude));
                }
                CrushRuntime::OnWarcry(radius);
                const auto wide = static_cast<float>(radius) / ModelEffects::kModelRadius;
                if (ancestral) {
                    ModelEffects::PlayOnPlayer(ModelEffects::kAvatarRise, 0.0f, player->GetScale(), Core::kAvatarRiseSec);
                    ModelEffects::Play(ModelEffects::kShockRing, from, wide, Core::kShockRingSec);
                } else ModelEffects::Play(ModelEffects::kIntimidate, from, wide, Core::kIntimidateSec);
                SoundEffects::Play(ancestral ? Core::SoundCue::AvatarRise : Core::SoundCue::Intimidate, from);
            });
        return {};
    }

    void OnIgnite(Actor* target, const Stats& stats, Serial generation)
    {
        if (!target || !g_engine || !g_pack || !g_config || stats.gemGeneration != 1 ||
            generation != CombatHooks::CombatGeneration() || g_pack->Generation() != 1) return;
        const auto now = g_engine->GetSnapshot();
        if (!now || now->gemGeneration != 1) return;
        for (const auto& slot : now->slotStats) {
            if (slot.gemId != Core::kAncestralCryId || !slot.gemInstanceId || !(slot.gloryCost > 0) ||
                (g_config->enforceGemRequirements && !slot.requirementMet)) continue;
            const auto* gem = g_pack->FindGem(slot.gemId, 1);
            const auto* main = gem ? gem->FindStatSet(1) : nullptr;
            if (!main) continue;
            const auto gain = main->GetEffectiveStat(slot.level, "active_skill_generates_mp_%_glory_per_ignite") / 100;
            if (gain > 0) PassiveRuntime::GainGlory(*now, gain * Power(target), generation, slot.gemInstanceId,
                target->GetFormID(), Core::GlorySource::Skill, &stats);
        }
    }

    Serial TakeAttack(bool melee, Serial generation)
    {
        if (!melee || !g_busy.load()) return 0;
        std::scoped_lock lock(g_lock);
        auto& s = g_state;
        if (generation != s.scene.generation || (!s.uses && !(s.remaining > 0))) return 0;
        const auto id = ++g_sequence;
        auto& attack = s.attacks[id % s.attacks.size()];
        attack = { id, s.intimidate, s.ancestor,
            { s.uses ? s.intimidate.skill.limit : 0u, s.remaining > 0 }, 12.0 };
        if (s.uses) --s.uses;
        return id;
    }

    void OnMeleeHit(Actor* target, const Core::WarcryEmpowerment& bonus, bool strike)
    {
        const auto id = bonus.rallyAction;
        if (!id || !target || !g_busy.load()) return;
        const auto at = target->GetPosition();
        std::scoped_lock lock(g_lock);
        auto& s = g_state;
        auto& attack = s.attacks[id % s.attacks.size()];
        if (id != attack.action || s.scene.generation != CombatHooks::CombatGeneration()) return;
        const auto next = attack.budget.Hit(strike && s.remaining > 0 &&
            attack.ancestor.instance == s.ancestor.instance, s.cooldown <= 0);
        if (next.shockwave) s.pending.push_back({ attack.intimidate, at, false });
        if (next.mortar) {
            s.cooldown = attack.ancestor.skill.mortarCooldown;
            s.pending.push_back({ attack.ancestor, at, true });
        }
    }

    void Tick(double dt)
    {
        if (!g_busy.load() || !(dt > 0) || !std::isfinite(dt)) return;
        const auto epoch = g_epoch.load();
        const auto scene = FieldScene::Current();
        const auto snap = g_engine->GetSnapshot();
        auto* player = Player::GetSingleton();
        if (!scene || !snap || !player || !ModState::AllowsGameplay()) { Reset(); return; }
        const auto at = player->GetPosition();
        const auto* state = player->AsActorState();
        const bool grounded = state && !state->IsSwimming() && !player->IsOnMount() && !player->IsInMidair();
        if (AncestralActive(scene->generation)) SkillCues::Wear(SkillCues::Body::Avatar, ModelEffects::kAvatarFlame);
        std::vector<Pulse> batch;
        std::vector<Meteor> meteors;
        Serial end{};
        {
            std::scoped_lock lock(g_lock);
            auto& s = g_state;
            if (g_epoch.load() != epoch) return;
            if (*scene != s.scene) {
                end = ClearLocked();
            } else {
                batch.swap(s.pending);
                meteors.swap(s.meteors);
                if (s.uses && !s.intimidate.Matches(*snap)) s.uses = 0;
                for (auto& action : s.attacks)
                    if (action.action && ((action.expires -= dt) <= 0 ||
                        (action.budget.waves && !action.intimidate.Matches(*snap)))) action = {};
                if (s.remaining > 0) {
                    const auto& cast = s.ancestor;
                    const auto& data = cast.skill;
                    const auto delta = at - s.last;
                    const auto distance = delta.Length();
                    if (!cast.Matches(*snap)) s.remaining = 0;
                    if (s.remaining > 0 && grounded && distance > 0) {
                        const auto move = distance * std::min(1.0, s.remaining / dt);
                        const auto crossed = s.steps.Advance(move, data.waveStep);
                        const auto dir = delta / distance;
                        for (unsigned i = 0; i < crossed.count; ++i) {
                            const auto offset = crossed.first + data.waveStep * i + data.waveOffset;
                            batch.push_back({ cast, s.last + dir * static_cast<float>(offset), false });
                        }
                    }
                    s.last = at;
                    s.cooldown = std::max(0.0, s.cooldown - dt);
                    s.remaining = std::max(0.0, s.remaining - dt);
                    if (!s.remaining) {
                        end = cast.instance;
                        s.ancestor = {};
                    }
                }
                if (!s.uses && !s.remaining && batch.empty() && meteors.empty() &&
                    std::ranges::none_of(s.attacks, [](const auto& a) { return a.budget.waves != 0; })) {
                    g_busy.store(false);
                }
            }
        }
        if (end) PassiveRuntime::EndGloryEffect(end);
        for (const auto& event : batch) {
            if (epoch != g_epoch.load()) return;
            if (event.eruption) Scatter(event, meteors);
            else Burst(event, *scene, epoch);
        }
        for (auto& m : meteors) {
            if (epoch != g_epoch.load()) return;
            m.left -= dt;
            if (m.left <= 0) {
                ModelEffects::Drop(ModelEffects::Owner::Rally, m.visual);
                Burst({ m.cast, m.end, true }, *scene, epoch);
            } else {
                const auto t = static_cast<float>(1 - m.left / kFlight);
                auto pos = m.start + (m.end - m.start) * t;
                pos.z += 240 * t * (1 - t);
                ModelEffects::Hold(ModelEffects::Owner::Rally, m.visual, ModelEffects::kEmberRock, pos, 1.0f);
            }
        }
        std::erase_if(meteors, [](const auto& m) { return m.left <= 0; });
        if (!meteors.empty()) {
            std::scoped_lock lock(g_lock);
            if (epoch == g_epoch.load()) meteors.swap(g_state.meteors);
        }
    }
}
