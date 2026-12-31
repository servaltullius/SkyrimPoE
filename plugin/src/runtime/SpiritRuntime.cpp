#include "PCH.h"
#include "runtime/SpiritRuntime.h"

#include "core/BuffShow.h"
#include "core/DataPack.h"
#include "core/EnergyShield.h"
#include "core/SkillSystem.h"
#include "core/SpiritSkills.h"
#include "core/StatEngine.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ModelEffects.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/RallyRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <mutex>
#include <random>
#include <vector>
#include <utility>

namespace SkyrimPoE::Runtime::SpiritRuntime
{
    namespace
    {
        const Core::DataPack* g_pack{};
        Core::StatEngine* g_engine{};
        Core::SkillSystem* g_skills{};
        constexpr auto kMetre = 10.0 * Core::kPoe2ToSkyrimDistanceScale;
        constexpr std::size_t kMaxDrops = 32;

        struct Scene
        {
            std::uint64_t run{};
            RE::FormID world{};
            bool operator==(const Scene&) const = default;
        };
        struct Drop
        {
            std::uint64_t id{}, owner{};
            RE::NiPoint3 at;
            double mana{}, seconds{}, rangeIncPct{};
            Scene scene;
        };
        struct State
        {
            std::uint64_t generation{};
            std::uint64_t recovery{};
            double cooldown{};
            Core::AncestralGate strikes;
            Core::PlatingStacks armour;
            Core::ManaRemnantGate critical;
            std::vector<Drop> drops;
        };
        State g_state;
        std::mutex g_mutex;
        std::uint64_t g_nextId{};

        double Roll()
        {
            thread_local std::mt19937 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0.0, 100.0)(rng);
        }

        Scene CurrentScene(RE::Actor* actor)
        {
            const auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return {};
            const auto* world = cell->IsExteriorCell() ? actor->GetWorldspace() : nullptr;
            return { MapDeviceRuntime::GetActiveRunId(), world ? world->GetFormID() : cell->GetFormID() };
        }

        bool Live(std::uint64_t generation)
        {
            return generation == CombatHooks::CombatGeneration() && SaveLoad::WorldGemGeneration() == 1 &&
                ModState::AllowsGameplay() && !MapDeviceRuntime::IsUninstallCleanupActive();
        }

        bool Sync(std::uint64_t generation)
        {
            if (generation != CombatHooks::CombatGeneration()) return false;
            if (g_state.generation != generation) {
                g_state = {};
                g_state.generation = generation;
            }
            return true;
        }

        void Spawn(RE::Actor* target, const Core::StatSnapshot& stats, bool death, std::uint64_t generation)
        {
            const auto& remnant = stats.spirit.remnant;
            if (!remnant.instance || !target || target->IsPlayerRef() ||
                !Live(generation) || remnant.mana <= 0.0 || remnant.seconds <= 0.0) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || SkillExecution::IsAllyOfPlayer(player, target)) return;
            const auto id = target->GetFormID();
            const auto ailments = AilmentRuntime::GetStateCopy(id);
            const bool elemental = ailments && (ailments->igniteRemaining > 0 || ailments->chillRemaining > 0 ||
                ailments->shockRemaining > 0 || ailments->poise[static_cast<std::size_t>(Core::PoiseKind::Freeze)].activeRemaining > 0 ||
                ailments->poise[static_cast<std::size_t>(Core::PoiseKind::Electrocute)].activeRemaining > 0);
            if (!elemental) return;
            const Scene scene = CurrentScene(target);
            if (!scene.world || scene != CurrentScene(player)) return;
            auto pos = target->GetPosition();
            pos.z += 14.0f;
            const auto& p = stats.passiveAilments;
            // A delayed projectile can retain the old snapshot after the reserving
            // gem was replaced. Do not create or consume another gem's drops.
            const auto active = g_engine ? g_engine->GetSnapshot() : nullptr;
            if (!active || !Core::ManaRemnantGate::HasOwner(remnant.instance,
                active->spirit.remnant.instance)) return;
            std::scoped_lock lock(g_mutex);
            if (!Sync(generation)) return;
            if (death ? !Core::ManaRemnantGate::OnKill(remnant, true, Roll()) :
                !g_state.critical.OnCritical(remnant, true)) return;
            const auto count = Core::RemnantCount(p.remnantExtraChancePct, remnant.extraChancePct, Roll());
            for (unsigned i = 0; i < count; ++i) {
                if (g_state.drops.size() >= kMaxDrops) g_state.drops.erase(g_state.drops.begin());
                const double amount = remnant.mana * (Roll() < p.remnantDoubleChancePct ? 2.0 : 1.0);
                g_state.drops.push_back({ ++g_nextId, remnant.instance, pos, amount, remnant.seconds, remnant.rangeIncPct, scene });
                pos.x += 18.f;
            }
        }
    }

    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config*, Core::SkillSystem* skills)
    {
        g_pack = pack;
        g_engine = engine;
        g_skills = skills;
        Reset();
    }

    void Reset(bool finishRecovery)
    {
        // Death can interrupt the shield before Tick sees the end of the buff.
        // Revert/uninstall must never carry the old cooldown into another save.
        const auto generation = CombatHooks::CombatGeneration();
        std::uint64_t owner{};
        double cooldown{};
        {
            std::scoped_lock lock(g_mutex);
            if (finishRecovery && g_state.generation == generation) {
                owner = g_state.recovery;
                cooldown = g_state.cooldown;
            }
            g_state = {};
        }
        Core::GetPlayerEnergyShield().EndConvalescence();
        if (owner && g_skills && Live(generation))
            g_skills->StartCooldown(owner, cooldown);
        CombatHooks::ClearRemnantMana();
    }

    void OnHit(const PassiveRuntime::HitReport& hit)
    {
        if (hit.critical && hit.target && hit.stats) Spawn(hit.target, *hit.stats, false, hit.generation);
    }

    void OnDeath(RE::Actor* target, bool killedByPlayer, std::uint64_t generation)
    {
        if (killedByPlayer && g_engine) {
            const auto snapshot = g_engine->GetSnapshot();
            if (snapshot) Spawn(target, *snapshot, true, generation);
        }
    }

    void OnFullBreak(const Core::StatSnapshot& stats, Core::MonsterRarity rarity, bool boss, std::uint64_t generation)
    {
        if (!stats.spirit.plating.instance || !Live(generation)) return;
        const auto active = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (!active || active->spirit.plating.instance != stats.spirit.plating.instance) return;
        std::scoped_lock lock(g_mutex);
        if (Sync(generation)) g_state.armour.Gain(stats.spirit.plating, rarity, boss);
    }

    void ApplyBuffs(Core::SkillBuffs& buffs)
    {
        std::scoped_lock lock(g_mutex);
        if (g_state.generation == CombatHooks::CombatGeneration()) {
            buffs.platingGem = g_state.armour.Owner();
            buffs.platingStacks = g_state.armour.Count();
        }
    }

    View GetView(std::uint64_t gem)
    {
        View out;
        std::scoped_lock lock(g_mutex);
        if (!gem || g_state.generation != CombatHooks::CombatGeneration()) return out;
        if (g_state.armour.Owner() == gem) out.plating = g_state.armour.Count();
        out.drops = static_cast<unsigned>(std::ranges::count(g_state.drops, gem, &Drop::owner));
        out.recovering = g_state.recovery == gem;
        out.strikeWait = g_state.strikes.Remaining(gem);
        return out;
    }

    bool TakeAncestral(const Core::ComputedSkillStats& skill, std::uint64_t generation)
    {
        if (!g_pack || !g_engine || !skill.gemInstanceId || !Live(generation)) return false;
        const auto* def = g_pack->FindGem(skill.gemId, 1);
        if (!def || !def->skillTypes.contains("Strike") || def->skillTypes.contains("HasUsageCondition") ||
            def->skillTypes.contains("CannotSpiritStrike")) return false;
        const bool cry = def->skillTypes.contains("Melee") && RallyRuntime::AncestralActive(generation);
        const auto stats = g_engine->GetSnapshot();
        if (!stats || (!cry && !(skill.supportDamage.ancestralStrikeIntervalSec > 0.0))) return false;
        std::scoped_lock lock(g_mutex);
        if (!Sync(generation)) return false;
        for (std::size_t i = 0; i < stats->slotStats.size(); ++i) {
            if (stats->slotStats[i].gemInstanceId != skill.gemInstanceId) continue;
            return g_state.strikes.Take(skill.gemInstanceId, skill.supportDamage.ancestralStrikeIntervalSec, cry);
        }
        return false;
    }

    std::string WhyNotReady(std::uint8_t slot, const Core::StatSnapshot& stats)
    {
        if (!g_skills || slot >= stats.slotStats.size() || !stats.spirit.recovery.instance ||
            stats.slotStats[slot].gemInstanceId != stats.spirit.recovery.instance || !stats.slotStats[slot].auraActive)
            return POE_MOD_TITLE ": 먼저 요양을 켜세요.";
        const auto& pool = Core::GetPlayerEnergyShield();
        const auto shield = pool.Snapshot();
        if (pool.Convalescing()) return POE_MOD_TITLE ": 요양이 이미 진행 중입니다.";
        if (shield.max <= 0 || shield.rechargeRate <= 0) return POE_MOD_TITLE ": 에너지 보호막을 재충전할 수 없습니다.";
        if (shield.current >= shield.max) return POE_MOD_TITLE ": 에너지 보호막이 가득 찼습니다.";
        std::scoped_lock lock(g_mutex);
        if (g_state.recovery) return POE_MOD_TITLE ": 요양을 마무리하고 있습니다.";
        return {};
    }

    std::string Use(std::uint8_t slot, const Core::StatSnapshot& stats)
    {
        if (const auto why = WhyNotReady(slot, stats); !why.empty()) return why;
        const auto generation = CombatHooks::CombatGeneration();
        const auto& skill = stats.slotStats[slot];
        if (!Live(generation) || !(skill.cooldownSec > 0))
            return POE_MOD_TITLE ": 지금은 요양을 사용할 수 없습니다.";
        std::scoped_lock lock(g_mutex);
        if (!Sync(generation) || g_state.recovery || !Core::GetPlayerEnergyShield().BeginConvalescence(stats.spirit.recovery.seconds))
            return POE_MOD_TITLE ": 재충전 상태가 바뀌었습니다.";
        g_state.recovery = skill.gemInstanceId;
        g_state.cooldown = skill.cooldownSec;
        return {};
    }

    void Tick(double seconds)
    {
        if (!g_engine || !std::isfinite(seconds) || !(seconds > 0)) return;
        const auto generation = CombatHooks::CombatGeneration();
        const auto stats = g_engine->GetSnapshot();
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!stats || stats->gemGeneration != 1 || !Live(generation) || !player || player->IsDead()) {
            Reset(player && player->IsDead());
            return;
        }
        const auto scene = CurrentScene(player);
        const auto pos = player->GetPosition();
        std::vector<Drop> visible;
        bool collected = false;
        double restore = 0.0;
        std::uint64_t ended{};
        double cooldown{};
        unsigned plates{};
        {
            std::scoped_lock lock(g_mutex);
            if (!Sync(generation)) return;
            auto& state = g_state;
            state.armour.Advance(seconds, stats->spirit.plating);
            plates = state.armour.Count();
            state.critical.Advance(seconds);
            if (state.recovery && (state.recovery != stats->spirit.recovery.instance ||
                    !Core::GetPlayerEnergyShield().Convalescing())) {
                ended = std::exchange(state.recovery, 0);
                cooldown = std::exchange(state.cooldown, 0.0);
                Core::GetPlayerEnergyShield().EndConvalescence();
            }
            state.strikes.Advance(seconds);
            std::erase_if(state.drops, [&](Drop& item) {
                item.seconds -= seconds;
                if (item.seconds <= 0.0 || scene != item.scene ||
                    !Core::ManaRemnantGate::HasOwner(item.owner, stats->spirit.remnant.instance)) return true;
                const auto distance = pos.GetDistance(item.at);
                if (distance <= Core::RemnantReach(kMetre, stats->passiveAilments.remnantRangeIncPct, item.rangeIncPct)) {
                    collected = true;
                    if (Core::ManaRemnantGate::CanRestore(item.owner, stats->spirit.remnant.instance, stats->bloodMagic))
                        restore += item.mana;
                    return true;
                }
                if (distance < 30 * kMetre) visible.push_back(item);
                return false;
            });
        }
        if (generation != CombatHooks::CombatGeneration()) return;
        if (ended && g_skills) g_skills->StartCooldown(ended, cooldown);
        for (const auto& drop : visible)
            ModelEffects::Hold(ModelEffects::Owner::ManaRemnant, drop.id, ModelEffects::kRemnantMana, drop.at, 1.0f);
        // 주운 판금은 많을수록 여러 겹으로 몸을 돈다.
        const int layers = Core::ShardSetsFor(plates, stats->spirit.plating.maximum);
        for (int i = 0; i < layers; ++i)
            SkillCues::Wear(SkillCues::Body::Scrap, ModelEffects::kScrapPlates, -9.0f * static_cast<float>(i), 1.0f + 0.12f * static_cast<float>(i),
                2.1f * static_cast<float>(i), static_cast<std::uint32_t>(i));
        if (collected) {
            // Like infusions, collection counts even without a usable resource pool.
            PassiveRuntime::Record(Core::PassiveCondition::CollectedRemnant, generation);
            if (restore > 0) CombatHooks::GainRemnantMana(*stats, restore, generation);
            SoundEffects::Play(Core::SoundCue::CollectMana, pos);
            ModelEffects::PlayOnPlayer(ModelEffects::kAuraOn[static_cast<std::size_t>(Core::AuraTint::Blue)], 0.0f, 0.6f * player->GetScale(), 0.6f);
        }
    }
}
