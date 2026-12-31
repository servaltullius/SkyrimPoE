#include "PCH.h"
#include "runtime/RallyRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/CrushRuntime.h"
#include "runtime/BowExpansionRuntime.h"

#include "core/BuffShow.h"
#include "core/DamageConversion.h"
#include "core/GrantedSkills.h"
#include "core/PowerSkills.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/FieldScene.h"
#include "runtime/FieldSpellRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/SkillCues.h"
#include "runtime/SkillMotion.h"
#include "runtime/SoundEffects.h"

#include <cmath>
#include <limits>
#include <random>
#include <unordered_map>
#include <utility>

namespace SkyrimPoE::Runtime::WarcryRuntime
{
    namespace
    {
        struct Link
        {
            Core::WarcrySkill skill;
            Core::LinkedLoss losses;
            std::size_t living{};
        };
        struct Member
        {
            RE::ActorHandle actor;
            std::shared_ptr<Link> group;
            Core::LinkedLoss::Member share;
            double remaining{};
            bool dead{};
        };
        struct Mark
        {
            RE::ActorHandle actor;
            Core::WarcrySkill skill;
            std::shared_ptr<const Core::StatSnapshot> stats;
            std::uint8_t slot{};
            unsigned power{};
        };
        struct Burst
        {
            Mark origin;
            RE::NiPoint3 at;
            double delay{};
        };
        struct Loss
        {
            RE::ActorHandle actor;
            double amount{};
        };
        struct State
        {
            FieldScene scene;
            Core::WarcryCharges infernal, whispers;
            std::unordered_map<RE::FormID, Mark> marked;
            std::unordered_map<RE::FormID, Member> linked;
            std::vector<Burst> bursts;
            std::vector<Loss> pending;
        };

        Core::StatEngine* g_engine{};
        const Core::DataPack* g_pack{};
        const Core::Config* g_config{};
        std::mutex g_lock;
        State g_state;
        std::atomic<std::uint64_t> g_epoch{};
        constexpr auto kNoLink = std::numeric_limits<std::uint64_t>::max();
        std::atomic<std::uint64_t> g_linkGeneration{ kNoLink };
        thread_local bool g_sharingLifeLoss{};
        struct SharingLifeLoss
        {
            bool previous = std::exchange(g_sharingLifeLoss, true);
            ~SharingLifeLoss() { g_sharingLifeLoss = previous; }
        };

        // 저주받은 자의 속삭임에 묶인 적을 잇는 실. 이따금 보이고, 피해를 나눌 때는 바로 보인다. 주 갱신에서만 쓴다.
        constexpr std::size_t kMostLinksShown = 10;
        constexpr double kLinkEverySec = 1.2;
        double g_linkWait{};

        void ShowLink(const RE::NiPoint3& from, const RE::NiPoint3& to)
        {
            ModelEffects::PlayAlong(ModelEffects::kWhisperLink, from, to, 200.0f, Core::kWhisperLinkSec, 0.0f);
        }

        void ShowState(const std::vector<RE::ActorHandle>& marked, const std::vector<RE::ActorHandle>& linked, bool infernal, double dt)
        {
            if (infernal) SkillCues::Wear(SkillCues::Body::Infernal, ModelEffects::kEmberCoat);
            for (const auto& handle : marked)
                if (const auto actor = handle.get(); actor && !actor->IsDead()) SkillCues::Cover(SkillCues::Coat::Ember, *actor);
            if ((g_linkWait -= dt) > 0) return;
            g_linkWait = kLinkEverySec;
            RE::NiPointer<RE::Actor> last;
            for (std::size_t i = 0; i < std::min(linked.size(), kMostLinksShown + 1); ++i) {
                auto actor = linked[i].get();
                if (!actor || actor->IsDead() || !actor->Is3DLoaded()) continue;
                if (last) ShowLink(ModelEffects::BodyCenter(*last), ModelEffects::BodyCenter(*actor));
                last = std::move(actor);
            }
        }

        void Settle(Member& member)
        {
            const double amount = member.share.Due(member.group->losses);
            if (amount > 0.0 && !member.dead) g_state.pending.push_back({ member.actor, amount });
            member.share.exempt = member.group->losses.total;
        }

        void Detonate(const Burst& burst, const FieldScene& scene, std::uint64_t epoch)
        {
            const auto& mark = burst.origin;
            const auto& skill = mark.skill;
            const auto& stats = *mark.stats;
            const auto& slot = stats.slotStats[mark.slot];
            const double radius = skill.explosionRadius;
            BowExpansionRuntime::IgniteArea(burst.at, static_cast<float>(radius), scene.generation);
            SkillExecution::SpawnAreaVfx(burst.at, FormIds::kVfxFireBurst, static_cast<float>(radius));
            SoundEffects::Play(Core::SoundCue::FireBurst, burst.at);
            static thread_local std::mt19937_64 rng{ std::random_device{}() };
            std::uniform_real_distribution<double> roll(0.0, 1.0);
            auto attack = Core::RollGrantedAttack(skill.explosionMultiplier * slot.supportAreaDamageMult, stats, roll(rng), roll(rng));
            Core::ConvertCombust(attack.base, skill.fireMorePerPower, mark.power);
            // Combust는 발동 공격이다. 한 폭발에 한 번만 속삭임의 강화를 소모한다.
            const auto extra = TakeAttack(false, scene.generation);
            for (const auto& actor : scene.Collect(burst.at, radius)) {
                if (epoch != g_epoch.load() || scene != FieldScene::Current()) return;
                auto* target = actor.get();
                const auto life = PassiveRuntime::TargetLife(target);
                const auto damage = ResolveNativeHit(target, attack.base, stats,
                    { .attack = true, .area = true, .triggered = true, .supportDamage = slot.supportDamage, .warcry = extra },
                    false, stats.mainHandMace, slot.dealNoElemental, slot.dealNoChaos,
                    attack.critical ? stats.grantedTargetCritical : Core::TargetCriticalBonus{});
                const auto poe = damage.hit.TotalAverage();
                const double raw = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
                if (!(poe > 0 && raw > 0)) continue;
                const auto strongest = std::ranges::max_element(damage.hit.byType, {}, &Core::DamageRange::Average);
                const auto type = static_cast<Core::DamageType>(strongest - damage.hit.byType.begin());
                double dealt{};
                if (!SkillExecution::DealDirectSkillDamage(target, raw, type, false, false, false,
                        Core::PhysicalDamageFraction(damage.hit), &damage.hit, &slot.penetrationPct, &stats,
                        false, &dealt, SkillExecution::Origin::SecondaryAttack) || epoch != g_epoch.load()) continue;
                FieldSpellRuntime::FromCorpse(mark.actor, target, scene.generation);
                PassiveRuntime::RecordHit({ target, attack.critical, true, &stats, scene.generation, damage.openingLife });
                Core::SkillAilmentModifiers modifiers;
                modifiers.damageDealtPoe = dealt * poe / raw;
                modifiers.cannotPoison = slot.dealNoChaos;
                (void)AilmentRuntime::ApplyPlayerHitAilments(target, damage.ailments, attack.critical,
                    AilmentRuntime::HitKind::Attack, slot.igniteChancePct, false, 0, slot.supportPoisonChancePct, 0,
                    false, 0, modifiers, &slot.penetrationPct, false, life, scene.generation);
            }
        }
    }

    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack, const Core::Config* config)
    {
        g_engine = engine;
        g_pack = pack;
        g_config = config;
        Reset();
    }

    void Reset()
    {
        std::scoped_lock lock(g_lock);
        ++g_epoch;
        g_linkGeneration.store(kNoLink);
        g_state = {};
    }

    View GetView(bool infernal)
    {
        std::scoped_lock lock(g_lock);
        if (g_state.scene.generation != CombatHooks::CombatGeneration()) return {};
        View result;
        result.remaining = infernal ? g_state.infernal.remaining : g_state.whispers.remaining;
        const auto count = [&](double seconds) {
            if (!(seconds > 0)) return;
            ++result.enemies;
            result.seconds = std::max(result.seconds, seconds);
        };
        if (infernal) {
            for (const auto& [id, mark] : g_state.marked) count(mark.skill.duration);
        } else {
            for (const auto& [id, link] : g_state.linked) if (!link.dead) count(link.remaining);
        }
        return result;
    }

    std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats)
    {
        if (!g_pack || !g_config || !g_engine || stats.gemGeneration != 1 || slot >= stats.slotStats.size() ||
            !Core::IsWarcry(stats.slotStats[slot].gemId) || !stats.slotStats[slot].gemInstanceId ||
            MapDeviceRuntime::IsUninstallCleanupActive() || MapDeviceRuntime::IsDeathEscapeInFlight())
            return POE_MOD_TITLE ": 지금은 함성을 사용할 수 없습니다.";
        return {};
    }

    bool CanBypassCooldown(const Core::StatSnapshot& stats, std::uint8_t slot)
    {
        return stats.gemGeneration == 1 && slot < stats.slotStats.size() &&
            stats.slotStats[slot].gemId == Core::kInfernalCryId &&
            PassiveRuntime::ReadTotemResources(CombatHooks::CombatGeneration()).endurance > 0;
    }

    std::string Use(std::uint8_t index, const Core::StatSnapshot& stats, bool bypassCooldown)
    {
        if (auto reason = WhyNotReady(index, stats); !reason.empty()) return reason;
        const auto epoch = g_epoch.load();
        const auto scene = FieldScene::Current();
        const auto snapshot = g_engine->GetSnapshot();
        if (!scene || snapshot.get() != &stats) return POE_MOD_TITLE ": 함성 사용 조건이 바뀌었습니다.";
        const auto& slot = stats.slotStats[index];
        const auto saved = SaveLoad::GetStateCopy();
        const auto& item = saved.slots[index];
        if (!item.occupied || item.gem.instanceId != slot.gemInstanceId || item.gem.gemId != slot.gemId)
            return POE_MOD_TITLE ": 장착한 함성 젬이 바뀌었습니다.";
        auto skill = Core::ReadWarcry(*g_pack, slot.gemId, item.gem.level, stats.requiredAttributeSkillLevels,
            stats.SkillQuality(item.gem.quality));
        if (!skill) return POE_MOD_TITLE ": 함성 젬의 수치를 읽을 수 없습니다.";
        skill->duration *= stats.skillDurationMultiplier * slot.supportDamage.durationMult;
        skill->radius *= slot.areaMult;
        skill->explosionRadius *= slot.areaMult;
        if (!(skill->duration > 0 && skill->radius > 0) || !std::isfinite(skill->duration + skill->radius))
            return POE_MOD_TITLE ": 함성의 지속 시간이나 범위를 확인할 수 없습니다.";
        const auto at = RE::PlayerCharacter::GetSingleton()->GetPosition();
        struct Target { RE::FormID id; RE::ActorHandle actor; unsigned power; };
        std::vector<Target> targets;
        unsigned total{};
        for (const auto& actor : scene->Collect(at, skill->radius)) {
            const auto handle = actor->GetHandle();
            if (!handle) continue;
            const auto id = actor->GetFormID();
            const auto profile = MonsterRuntime::GetProfileCopy(id);
            const unsigned power = Core::MonsterPower(profile ? profile->rarity : Core::MonsterRarity::Normal,
                SkillExecution::IsBossOrDragon(actor.get()));
            targets.push_back({ id, handle, power });
            total += power;
        }
        if (epoch != g_epoch.load() || scene != FieldScene::Current())
            return POE_MOD_TITLE ": 함성을 사용할 수 없는 상태입니다.";
        if (bypassCooldown && (!skill->CanBypass(PassiveRuntime::ReadTotemResources(scene->generation).endurance) ||
                !PassiveRuntime::SpendTotemCharges(stats, 1, 0, scene->generation)))
            return POE_MOD_TITLE ": 인내 충전이 부족합니다.";
        {
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load() || scene->generation != CombatHooks::CombatGeneration())
                return POE_MOD_TITLE ": 함성 사용 중 전투가 끝났습니다.";
            if (g_state.scene != *scene) {
                g_linkGeneration.store(kNoLink);
                g_state = {};
                g_state.scene = *scene;
            }
            auto& charges = skill->infernal ? g_state.infernal : g_state.whispers;
            charges.Replace(*skill, total);
            if (skill->infernal) {
                for (const auto& t : targets)
                    g_state.marked.insert_or_assign(t.id, Mark{ t.actor, *skill, snapshot, index, t.power });
            } else {
                auto group = std::make_shared<Link>(Link{ *skill, {}, targets.size() });
                for (const auto& t : targets) {
                    if (const auto it = g_state.linked.find(t.id); it != g_state.linked.end()) {
                        auto& old = it->second;
                        Settle(old);
                        if (!old.dead) --old.group->living;
                    }
                    g_state.linked.insert_or_assign(t.id, Member{ t.actor, group, {}, skill->duration });
                }
                if (g_state.linked.size() >= 2) g_linkGeneration.store(scene->generation);
            }
        }
        // Decision 549 reserves the equipment and passive shout event for an actual Skyrim shout.
        std::vector<RE::ActorHandle> heard;
        if (!skill->infernal)
            for (std::size_t i = 0; i < std::min(targets.size(), kMostLinksShown); ++i) heard.push_back(targets[i].actor);
        constexpr double kCrySec = 0.9;
        SkillMotion::Play(Core::SkillMotion::Cry, kCrySec, Core::kCryDrawn);
        // 누르는 순간이 아니라 무기를 다 들고 외치는 때 터진다.
        SkillMotion::Later(Core::ContactSec(kCrySec, Core::kCryContact, Core::kCryDrawn),
            [scene = *scene, heard = std::move(heard), radius = skill->radius, infernal = skill->infernal] {
                const auto& player = *RE::PlayerCharacter::GetSingleton();
                if (FieldScene::Current() != scene || player.IsDead()) return;
                const auto from = player.GetPosition();
                CrushRuntime::OnWarcry(radius);
                if (infernal) {
                    ModelEffects::Play(ModelEffects::kFireCry, from, static_cast<float>(radius) / ModelEffects::kModelRadius, Core::kFireCrySec);
                    SoundEffects::Play(Core::SoundCue::InfernalCry, from);
                    return;
                }
                // 저주의 실이 플레이어에게서 들은 적마다 뻗는다.
                const auto mouth = from + RE::NiPoint3{ 0, 0, ModelEffects::ChestHeight(player) };
                ModelEffects::PlayOnPlayer(ModelEffects::kDespairHit, ModelEffects::ChestHeight(player), player.GetScale(), Core::kCurseHitSec);
                for (const auto& handle : heard)
                    if (const auto target = handle.get()) ShowLink(mouth, ModelEffects::BodyCenter(*target));
                SoundEffects::Play(Core::SoundCue::CurseDespair, from);
            });
        return {};
    }

    Core::WarcryEmpowerment TakeAttack(bool melee, std::uint64_t generation)
    {
        Core::WarcryEmpowerment result;
        {
            std::scoped_lock lock(g_lock);
            if (generation != CombatHooks::CombatGeneration()) return {};
            if (generation == g_state.scene.generation)
                result = { g_state.infernal.Take(melee), g_state.whispers.Take(true) };
        }
        result.rallyAction = RallyRuntime::TakeAttack(melee, generation);
        if (!(result.firePct || result.chaosPct || result.rallyAction)) return {};
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (!stats || stats->gemGeneration != 1 || generation != CombatHooks::CombatGeneration()) return {};
        if (stats->dealNoElemental) result.firePct = 0;
        if (stats->passiveAilments.dealOnlyFire) result.chaosPct = 0;
        return result;
    }

    bool IsLinkActive(std::uint64_t generation) noexcept
    {
        return !g_sharingLifeLoss && generation != kNoLink && g_linkGeneration.load() == generation;
    }

    void OnChaosDamage(RE::Actor* target, double chaosLossSkyrim, std::uint64_t generation)
    {
        if (!IsLinkActive(generation) || !target || !(chaosLossSkyrim > 0.0) || !std::isfinite(chaosLossSkyrim)) return;
        const auto id = target->GetFormID();
        const auto handle = target->GetHandle();
        std::scoped_lock lock(g_lock);
        if (generation != g_state.scene.generation) return;
        const auto it = g_state.linked.find(id);
        if (it == g_state.linked.end() || it->second.actor != handle) return;
        auto& member = it->second;
        auto& group = *member.group;
        // DoDamage 내부에서 사망이 먼저 알려질 수 있다. 마지막 적중에는 방금 죽은 원천도 포함한다.
        group.losses.Add(member.share, chaosLossSkyrim, group.skill.SharedFraction(group.living + (member.dead ? 1 : 0)));
    }

    void OnDeath(RE::Actor* actor, std::uint64_t generation)
    {
        if (!actor) return;
        const auto id = actor->GetFormID();
        const auto handle = actor->GetHandle();
        const auto at = actor->GetPosition();
        std::scoped_lock lock(g_lock);
        if (generation != g_state.scene.generation) return;
        const auto link = g_state.linked.find(id);
        if (link != g_state.linked.end() && link->second.actor == handle && !link->second.dead) {
            link->second.dead = true;
            --link->second.group->living;
        }
        const auto it = g_state.marked.find(id);
        if (it == g_state.marked.end() || it->second.actor != handle) return;
        const auto& mark = it->second;
        // Death can be synchronous inside a prior burst or shared loss. Each mark detonates
        // once, on a subsequent update. Erasing it here also handles a duplicate death event.
        g_state.bursts.push_back({ mark, at, mark.skill.explosionDelay });
        g_state.marked.erase(it);
    }

    void Tick(double dt)
    {
        if (!(dt > 0) || !std::isfinite(dt)) return;
        const auto epoch = g_epoch.load();
        {
            std::scoped_lock lock(g_lock);
            if (!g_state.infernal.remaining && !g_state.whispers.remaining && g_state.marked.empty() &&
                g_state.linked.empty() && g_state.bursts.empty() && g_state.pending.empty()) return;
        }
        const auto scene = FieldScene::Current();
        std::vector<Burst> bursts;
        std::vector<Loss> losses;
        std::vector<RE::ActorHandle> marked, linked;
        bool infernal{};
        {
            std::scoped_lock lock(g_lock);
            if (epoch != g_epoch.load()) return;
            if (!scene || *scene != g_state.scene) {
                g_linkGeneration.store(kNoLink);
                g_state = {};
                return;
            }
            for (auto& [id, mark] : g_state.marked) mark.skill.duration -= dt;
            std::erase_if(g_state.marked, [](const auto& entry) { return entry.second.skill.duration <= 0; });
            for (auto& [id, member] : g_state.linked) {
                Settle(member);
                member.remaining -= dt;
            }
            std::erase_if(g_state.linked, [](const auto& entry) {
                return entry.second.dead || entry.second.remaining <= 0;
            });
            if (g_state.linked.size() < 2) g_linkGeneration.store(kNoLink);
            for (const auto& [id, mark] : g_state.marked) marked.push_back(mark.actor);
            for (const auto& [id, member] : g_state.linked) linked.push_back(member.actor);
            infernal = g_state.infernal.remaining > 0;
            losses.swap(g_state.pending);
            for (auto& burst : g_state.bursts) {
                burst.delay -= dt;
                if (burst.delay <= 0) bursts.push_back(burst);
            }
            std::erase_if(g_state.bursts, [](const auto& burst) { return burst.delay <= 0; });
        }
        if (!losses.empty()) g_linkWait = 0;
        ShowState(marked, linked, infernal, dt);
        for (const auto& loss : losses) {
            if (epoch != g_epoch.load() || scene != FieldScene::Current()) return;
            const auto actor = loss.actor.get();
            if (!scene->Eligible(actor.get())) continue;
            // Only the shared life loss itself is ineligible for sharing. Combust is a new attack.
            const SharingLifeLoss guard;
            SkillExecution::LoseLinkedLife(actor.get(), loss.amount);
        }
        for (const auto& burst : bursts) {
            if (epoch != g_epoch.load() || scene != FieldScene::Current()) return;
            Detonate(burst, *scene, epoch);
        }
    }
}
