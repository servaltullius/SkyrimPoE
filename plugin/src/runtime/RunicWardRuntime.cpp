#include "PCH.h"
#include "runtime/RunicWardRuntime.h"

#include "core/RunicWard.h"
#include "core/MonsterModSystem.h"
#include "runtime/AutoTest.h"
#include "core/StatEngine.h"
#include "runtime/CombatHooks.h"
#include "runtime/FormIds.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"

#include <map>
#include <random>

namespace SkyrimPoE::Runtime::RunicWardRuntime
{
    namespace
    {
        using Rules = Core::RunicWardRules;
        using Site = std::pair<int, int>;
        constexpr double kMetre = 10.0 * Core::kPoe2ToSkyrimDistanceScale;
        struct Scene
        {
            std::uint64_t generation{};
            std::uint64_t run{};
            RE::FormID world{};
            bool operator==(const Scene&) const = default;
        };
        struct Remnant
        {
            RE::NiPoint3 position;
            double remaining;
            double gain;
        };
        struct Ground
        {
            Site site;
            RE::NiPoint3 position;
        };
        struct State
        {
            Scene scene;
            Core::GrantedSkillSource source;
            Core::RunicWard ward;
            bool enabled{};
            double activation{};
            double returnSeconds{};
            double nextScan{};
            double nextVisual{};
            double more{};
            std::optional<Site> standing;
            std::vector<Ground> sites;
            std::map<Site, double> dissipated;
            std::vector<Remnant> drops;

            void Disperse()
            {
                if (standing) dissipated[*standing] = returnSeconds;
                standing.reset();
                more = 0;
            }
        };
        struct Frame
        {
            Scene scene;
            RE::PlayerCharacter* player;
            std::shared_ptr<const Core::StatSnapshot> stats;
            Rules rules;
        };

        Core::StatEngine* g_engine{};
        std::mutex g_mutex;
        State g_state;
        std::uint64_t g_epoch{};

        double Roll()
        {
            thread_local std::mt19937 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0.0, 100.0)(rng);
        }

        RE::FormID WorldOf(RE::Actor* actor)
        {
            auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return 0;
            if (!cell->IsExteriorCell()) return cell->GetFormID();
            const auto* world = actor->GetWorldspace();
            return world ? world->GetFormID() : 0;
        }

        std::optional<Frame> Current()
        {
            if (!g_engine) return {};
            const auto stats = g_engine->GetSnapshot();
            if (!stats || stats->grantedSkills.empty()) return {};
            const auto rules = Rules::FromSnapshot(*stats);
            if (!rules || SaveLoad::WorldGemGeneration() != 1 || MapDeviceRuntime::IsUninstallCleanupActive() ||
                MapDeviceRuntime::IsDeathEscapeInFlight()) return {};
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsDead() || !player->Is3DLoaded()) return {};
            const auto world = WorldOf(player);
            const auto run = MapDeviceRuntime::GetActiveRunId();
            if (!world || (run && !MapDeviceRuntime::IsRunRewardable(run))) return {};
            return Frame{ { CombatHooks::CombatGeneration(), run, world }, player, stats, *rules };
        }

        // Caller holds g_mutex. Only a new allocation or game generation starts a new pool.
        void Sync(const Frame& frame)
        {
            auto& s = g_state;
            if (s.source != frame.rules.source || s.scene.generation != frame.scene.generation) {
                ++g_epoch;
                s = {};
                s.source = frame.rules.source;
            }
            if (s.scene != frame.scene) {
                ++g_epoch;
                s.scene = frame.scene;
                s.dissipated.clear();
                s.sites.clear();
                s.drops.clear();
                s.standing.reset();
                s.more = s.nextScan = s.nextVisual = 0;
            }
            s.ward.SetMaximum(frame.stats->maxRunicWard);
            s.returnSeconds = frame.rules.returnSeconds;
            if (s.enabled != frame.rules.enabled) {
                ++g_epoch;
                s.enabled = frame.rules.enabled;
                s.activation = s.enabled ? 1.0 : 0.0;
                s.sites.clear();
                s.drops.clear();
                s.standing.reset();
                s.more = s.nextScan = s.nextVisual = 0;
            }
            if (s.standing && s.ward.Amount() <= 0) s.Disperse();
        }

        void Spawn(State& s, const Frame& frame, const RE::NiPoint3& pos, bool killed, double roll)
        {
            if (s.scene != frame.scene || s.source != frame.rules.source || !s.enabled || s.activation > 0 ||
                !s.ward.TrySpawn(frame.rules, killed, roll)) return;
            const auto& p = frame.stats->passiveAilments;
            const double gain = frame.rules.recovery * std::max(0.0, 1.0 + p.remnantEffectIncPct / 100.0);
            const unsigned count = Roll() < p.remnantExtraChancePct ? 2 : 1;
            for (unsigned i = 0; i < count; ++i)
                s.drops.push_back({ pos, frame.rules.durationSeconds, gain * (Roll() < p.remnantDoubleChancePct ? 2 : 1) });
            s.nextVisual = 0;
        }

        void CollectOrExpire(State& s, const Frame& frame, const RE::NiPoint3& pos, double dt, bool& collected,
            std::vector<RE::NiPoint3>* visual)
        {
            const auto& p = frame.stats->passiveAilments;
            // Skyrim pickup distance is provisional. Apply increased pickup range only to Remnants.
            const double radius = kMetre * std::max(0.0, 1.0 + p.remnantRangeIncPct / 100.0);
            std::erase_if(s.drops, [&](Remnant& drop) {
                drop.remaining -= dt;
                if (drop.remaining <= 0) return true;
                if (pos.GetDistance(drop.position) <= radius) {
                    s.ward.Recover(drop.gain);
                    collected = true;
                    return true;
                }
                if (visual && visual->size() < 12 && pos.GetDistance(drop.position) < 15 * kMetre)
                    visual->push_back(drop.position);
                return false;
            });
        }

        std::vector<Ground> FindSites(const Frame& frame, const RE::NiPoint3& pos)
        {
            std::vector<Ground> sites;
            for (const auto& site : Core::NearbyLeylines(frame.rules, frame.scene.world, pos.x / kMetre, pos.y / kMetre)) {
                RE::NiPoint3 loc{ static_cast<float>(site.east * kMetre), static_cast<float>(site.north * kMetre), pos.z };
                loc.z = ProjectileRuntime::GroundZ(frame.player, loc);
                if (std::isfinite(loc.z))
                    sites.push_back({ { site.x, site.y }, loc });
            }
            return sites;
        }

        void FindStanding(State& s, const RE::NiPoint3& pos, double radius, std::vector<RE::NiPoint3>* visual)
        {
            s.standing.reset();
            double closest = radius;
            for (const auto& ground : s.sites) {
                if (s.dissipated.contains(ground.site)) continue;
                const auto& loc = ground.position;
                if (visual) visual->push_back(loc);
                const auto distance = std::hypot(pos.x - loc.x, pos.y - loc.y);
                if (std::abs(pos.z - loc.z) <= 0.8 * kMetre && distance <= closest) {
                    closest = distance;
                    s.standing = ground.site;
                }
            }
        }
    }

    void Initialize(Core::StatEngine* engine)
    {
        g_engine = engine;
        Reset();
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        ++g_epoch;
        g_state = {};
    }

    void Refresh()
    {
        const auto frame = Current();
        if (!frame) return Reset();
        std::scoped_lock lock(g_mutex);
        Sync(*frame);
    }

    void OnEnemy(RE::Actor* target, bool killed, std::uint64_t generation)
    {
        const auto frame = Current();
        if (!frame || generation != frame->scene.generation || !frame->rules.enabled ||
            frame->rules.source != Rules::kRemnants || !target || target == frame->player ||
            target->IsDeleted() || !target->Is3DLoaded() || WorldOf(target) != frame->scene.world ||
            (!killed && SkillExecution::IsAllyOfPlayer(frame->player, target))) return;
        const auto run = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
        if (run && run != frame->scene.run) return;
        const auto pos = target->GetPosition();
        const auto roll = Roll();
        std::scoped_lock lock(g_mutex);
        Spawn(g_state, *frame, pos, killed, roll);
    }

    double Protect(const Core::StatSnapshot& stats, RE::PlayerCharacter* player, double raw,
        double difficulty, std::uint64_t generation, double deathLine)
    {
        if (!(stats.maxRunicWard > 0) || !player || !stats.passiveAilments.choiceRules || !(stats.poeMaxLife > 0) ||
            !(difficulty > 0) || !(raw > 0) || !std::isfinite(raw * difficulty)) return raw;
        const auto* av = player->AsActorValueOwner();
        if (!av || generation != CombatHooks::CombatGeneration()) return raw;
        const double life = av->GetActorValue(RE::ActorValue::kHealth);
        const double maximum = player->GetActorValueMax(RE::ActorValue::kHealth);
        if (life <= 0 || maximum <= 0 || raw * difficulty < life - deathLine) return raw;
        const double ratio = stats.poeMaxLife / maximum;
        std::scoped_lock lock(g_mutex);
        auto& s = g_state;
        if (!s.source.nodeId || s.scene.generation != generation || !(s.ward.Amount() > 0)) return raw;
        s.ward.SetMaximum(stats.maxRunicWard);
        const double damage = s.ward.Protect(life * ratio, raw * difficulty * ratio, deathLine * ratio);
        if (s.standing && s.ward.Amount() <= 0) s.Disperse();
        return damage / (difficulty * ratio);
    }

    double Amount()
    {
        std::scoped_lock lock(g_mutex);
        return g_state.ward.Amount();
    }

    double DamageMorePct(std::uint64_t generation)
    {
        std::scoped_lock lock(g_mutex);
        return g_state.scene.generation == generation ? g_state.more : 0.0;
    }

    static void AdvanceFrame(const Frame& active, double seconds, bool effects)
    {
        const auto* frame = &active;
        const auto& rules = frame->rules;
        const bool leyline = rules.source == Rules::kLeylines;
        const auto pos = frame->player->GetPosition();
        const double radius = leyline ? Core::PobCalcRadius(rules.radiusMetres * 10.0,
            frame->stats->GlobalAreaMultiplier()) * Core::kPoe2ToSkyrimDistanceScale : 0.0;
        bool scan;
        std::uint64_t epoch;
        {
            std::scoped_lock lock(g_mutex);
            Sync(*frame);
            auto& s = g_state;
            for (auto& entry : s.dissipated) entry.second -= seconds;
            std::erase_if(s.dissipated, [](const auto& site) { return site.second <= 0; });
            if (!s.enabled || s.activation > 0) {
                s.activation = std::max(0.0, s.activation - seconds);
                (void)s.ward.Advance(seconds);
                return;
            }
            epoch = g_epoch;
            scan = leyline && (s.nextScan -= seconds) <= 0;
        }
        // Keep Havok raycasts, actor access, history updates and visual creation outside the pool lock.
        auto sites = scan ? FindSites(*frame, pos) : std::vector<Ground>{};
        std::vector<RE::NiPoint3> visual;
        bool collected = false;
        {
            std::scoped_lock lock(g_mutex);
            auto& s = g_state;
            if (epoch != g_epoch) return;
            if (scan) {
                s.sites = std::move(sites);
                s.nextScan = 0.35;
            }
            const bool draw = effects && (s.nextVisual -= seconds) <= 0;
            if (draw) s.nextVisual = 1.25;
            if (leyline) FindStanding(s, pos, radius, draw ? &visual : nullptr);
            const double drain = s.standing ? rules.drainPerSecond : 0.0;
            if (s.ward.Advance(seconds, drain)) s.Disperse();
            s.more = s.standing ? rules.damageMorePct : 0;
            if (!leyline) CollectOrExpire(s, *frame, pos, seconds, collected, draw ? &visual : nullptr);
        }
        if (collected && effects) PassiveRuntime::Record(Core::PassiveCondition::CollectedRemnant, frame->scene.generation);
        for (auto& loc : visual) {
            loc.z += leyline ? 5.0f : 25.0f;
            SkillExecution::SpawnHarmlessVfx(loc, leyline ? FormIds::kVfxShockNova : FormIds::kVfxIceNova, {},
                leyline ? static_cast<float>(radius / 300.0) : 0.12f, 1.15f);
        }
    }

    void Update(double seconds)
    {
        if (!(seconds > 0) || !std::isfinite(seconds)) return;
        if (const auto frame = Current()) return AdvanceFrame(*frame, seconds, true);
        std::scoped_lock lock(g_mutex);
        if (g_state.source.nodeId) {
            ++g_epoch;
            g_state = {};
        }
    }

    Probe ProbeForTest(bool drain)
    {
        if (!AutoTest::IsChoiceTrial() || !SaveLoad::IsTestSessionOpen()) return { false, "시험 세션 없음" };
        auto frame = Current();
        if (!frame || frame->rules.source != (drain ? Rules::kLeylines : Rules::kRemnants) ||
            !frame->rules.enabled) return { false, "활성 룬 스킬 불일치" };
        // Sample only the body defence and the ground position or roll. Never give the player equipment
        // or send a lethal hit to the game. This frame still uses the live player, scene and skill plan.
        const auto sample = std::make_shared<Core::StatSnapshot>(*frame->stats);
        frame->stats = sample;
        sample->maxRunicWard = Rules::Maximum(1000, 0, 0, sample->passiveAilments.maxRunicWardIncPct);
        const auto pos = frame->player->GetPosition();
        const auto gen = frame->scene.generation;
        const auto* av = frame->player->AsActorValueOwner();
        if (!av || sample->maxRunicWard != 210 || !(sample->poeMaxLife > 0)) return { false, "갑옷 시험 수치 불일치" };
        const double life = av->GetActorValue(RE::ActorValue::kHealth);
        const double ratio = frame->player->GetActorValueMax(RE::ActorValue::kHealth) / sample->poeMaxLife;
        if (!(life > ratio) || ratio <= 0) return { false, "생명력 환산 실패" };
        Reset();
        AdvanceFrame(*frame, 1.0, false);
        if (drain) {
            {
                std::scoped_lock lock(g_mutex);
                g_state.ward.Recover(sample->maxRunicWard - g_state.ward.Amount());
                g_state.sites = { Ground{ { 0, 0 }, pos } };
                g_state.nextScan = 20;
            }
            AdvanceFrame(*frame, 1, false);
            const auto on = Amount();
            const auto bonus = DamageMorePct(gen);
            Core::MonsterHitResistance calc;
            calc.poe2 = true;
            calc.leylineMorePct = bonus;
            const auto mult = Core::MonsterModSystem::IncomingDamageMultiplier({}, Core::DamageType::Physical, calc);
            const auto remaining = Protect(*sample, frame->player, (life + 19 * ratio) / 2, 2, gen);
            const auto after = Amount();
            AdvanceFrame(*frame, 2, false);
            const auto exhausted = Amount();
            const auto lost = DamageMorePct(gen);
            AdvanceFrame(*frame, 7.9, false);
            const double regen = Amount();
            const bool off = DamageMorePct(gen) == 0;
            AdvanceFrame(*frame, 0.11, false);
            const bool ok = std::abs(on - (210 - 5582.0 / 60.0)) < 1e-6 && bonus == 29 &&
                std::abs(mult - 1.29) < 1e-6 && std::abs(after - on + 20) < 1e-5 &&
                std::abs(remaining * 2 - life + ratio) < 1e-5 && exhausted == 0 && lost == 0 &&
                off && std::abs(regen - 82.95) < 1e-5 && DamageMorePct(gen) == 29;
            return { ok, std::format("갑옷·좌표 주입. 수호 210→{:.3f}, 피해 ×{:.2f}, 치명 판정 후 {:.3f}, 고갈 {:.1f}, 7.9초 {:.3f}, 8초 뒤 +{}%.",
                on, mult, after, exhausted, regen, DamageMorePct(gen)) };
        }
        {
            std::scoped_lock lock(g_mutex);
            Spawn(g_state, *frame, pos, false, 49);
            Spawn(g_state, *frame, pos, false, 1);
            Spawn(g_state, *frame, pos, true, 25);
            if (g_state.drops.size() != 1) return { false, "이동 불가 제한 또는 처치 확률 불일치" };
        }
        AdvanceFrame(*frame, 0.1, false);
        const double one = Amount();
        {
            std::scoped_lock lock(g_mutex);
            Spawn(g_state, *frame, pos, true, 24);
        }
        AdvanceFrame(*frame, 0.1, false);
        const double two = Amount();
        {
            std::scoped_lock lock(g_mutex);
            auto distant = pos;
            distant.x += 300;
            Spawn(g_state, *frame, distant, true, 1);
        }
        AdvanceFrame(*frame, 7.9, false);
        {
            std::scoped_lock lock(g_mutex);
            if (g_state.drops.size() != 1) return { false, "먼 잔류물 조기 소멸" };
        }
        AdvanceFrame(*frame, 0.11, false);
        std::scoped_lock lock(g_mutex);
        return { std::abs(one - 216.55) < 1e-5 && two == 315 && g_state.drops.empty(),
            std::format("갑옷·확률 주입. 최대 210, 이동 불가 직후 중복 차단, 획득 {:.2f}→{:.2f}, 8초 뒤 남은 잔류물 {}.",
                one, two, g_state.drops.size()) };
    }
}
