#include "PCH.h"
#include "runtime/InfusionRuntime.h"

#include "core/StatEngine.h"
#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"

#include <random>
#include <span>

namespace SkyrimPoE::Runtime::InfusionRuntime
{
    namespace
    {
        using Kind = Core::InfusionKind;
        constexpr double kMetre = 10.0 * Core::kPoe2ToSkyrimDistanceScale;
        // 원소 착취의 표에는 잔류물 유지 시간이 없다. 다른 잔류물과 같은 25초를 쓴다(결정 504 잠정).
        constexpr double kRemnantSeconds = 25.0;
        constexpr std::size_t kMaxRemnants = 32;
        constexpr double kVisibleDistance = 30.0 * kMetre;

        struct Scene
        {
            std::uint64_t run{};
            RE::FormID world{};
            bool operator==(const Scene&) const = default;
        };
        struct Remnant
        {
            std::uint64_t id{};  // 화면 연출의 이름표
            RE::NiPoint3 position;
            double remaining = kRemnantSeconds;
            Kind kind{};
            bool twice{};     // 효과를 두 번 준다(잔류물 패시브)
            bool grounded{};  // 바닥 높이를 맞췄다
            double rangeIncPct{};
            bool infinitePickup{};  // 서리 폭탄이 남긴 잔류물에만 적용
        };
        struct State
        {
            std::uint64_t generation{};
            Scene scene;
            double clock{};
            Core::ElementalInfusions infusions;
            std::vector<Remnant> drops;
        };
        struct Frame
        {
            std::uint64_t generation;
            Scene scene;
            RE::PlayerCharacter* player;
            std::shared_ptr<const Core::StatSnapshot> stats;
        };

        Core::StatEngine* g_engine{};
        std::mutex g_mutex;
        State g_state;
        std::uint64_t g_nextRemnantId = 0;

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
            auto stats = g_engine->GetSnapshot();
            if (!stats || !stats->poe2Passives || !stats->passiveAilments.choiceRules || SaveLoad::WorldGemGeneration() != 1 ||
                MapDeviceRuntime::IsUninstallCleanupActive()) return {};
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsDead() || !player->Is3DLoaded()) return {};
            const auto world = WorldOf(player);
            if (!world) return {};
            return Frame{ CombatHooks::CombatGeneration(), { MapDeviceRuntime::GetActiveRunId(), world }, player, std::move(stats) };
        }

        // g_mutex를 쥐고 부른다. 주입은 플레이어를 따라다니지만 잔류물은 떨어진 장소에만 있다.
        void Sync(const Frame& frame)
        {
            if (g_state.generation != frame.generation) {
                g_state = {};
                g_state.generation = frame.generation;
            }
            if (g_state.scene != frame.scene) {
                g_state.scene = frame.scene;
                g_state.drops.clear();
            }
        }

        struct Models
        {
            const char* lying;      // 바닥에 떠 있는 잔류물
            const char* collected;  // 주울 때의 작은 섬광
        };
        Models ModelsFor(Kind kind)
        {
            switch (kind) {
            case Kind::Fire: return { ModelEffects::kRemnantFire, ModelEffects::kSnapFire };
            case Kind::Cold: return { ModelEffects::kRemnantCold, ModelEffects::kSnapCold };
            default: return { ModelEffects::kRemnantLightning, ModelEffects::kSnapLightning };
            }
        }

        // 잔류물 패시브(추가 생성, 두 배, 원소 평형)를 적용해 바닥에 놓는다.
        void Drop(const Frame& frame, std::span<const Kind> created, const RE::NiPoint3& position,
            bool infinitePickup = false, double extraChancePct = 0.0, double rangeIncPct = 0.0)
        {
            const auto& p = frame.stats->passiveAilments;
            std::vector<Remnant> made;
            for (const auto kind : created) {
                const unsigned count = Core::RemnantCount(p.remnantExtraChancePct, extraChancePct, Roll());
                for (unsigned i = 0; i < count; ++i)
                    made.push_back({ .position = position, .kind = frame.stats->infusionRules.RemnantFor(kind),
                        .twice = Roll() < p.remnantDoubleChancePct, .rangeIncPct = rangeIncPct, .infinitePickup = infinitePickup });
            }
            if (made.empty()) return;
            std::scoped_lock lock(g_mutex);
            Sync(frame);
            auto& drops = g_state.drops;
            for (auto& drop : made) {
                drop.id = ++g_nextRemnantId;
                SoundEffects::Play(SoundEffects::ForInfusion(SoundEffects::SoundCue::RemnantFire, drop.kind), drop.position);
                drops.push_back(drop);
            }
            if (drops.size() > kMaxRemnants) drops.erase(drops.begin(), drops.end() - kMaxRemnants);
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
        g_state = {};
    }

    void OnAilments(RE::Actor* target, const Core::StatSnapshot& stats, bool ignited, bool frozen, bool shocked,
        std::uint64_t generation)
    {
        const auto& rules = stats.infusionRules;
        if (!(ignited || frozen || shocked) || std::ranges::none_of(rules.remnantChancePct, [](double pct) { return pct > 0.0; })) return;
        const auto frame = Current();
        if (!frame || generation != frame->generation || !target || target == frame->player || target->IsDeleted() ||
            !target->Is3DLoaded() || WorldOf(target) != frame->scene.world || MapDeviceRuntime::IsDeathEscapeInFlight()) return;
        std::vector<Kind> created;
        for (const auto [caused, kind] : { std::pair{ ignited, Kind::Fire }, std::pair{ frozen, Kind::Cold }, std::pair{ shocked, Kind::Lightning } }) {
            if (caused && Roll() < rules.remnantChancePct[Core::Index(kind)]) created.push_back(kind);
        }
        Drop(*frame, created, target->GetPosition(), false, stats.spirit.siphonExtraChancePct, stats.spirit.siphonRangeIncPct);
    }

    void LeaveRemnants(Kind created, std::uint8_t count, const RE::NiPoint3& position, std::uint64_t generation,
        bool infinitePickup, double extraChancePct, double rangeIncPct)
    {
        const auto frame = Current();
        if (!frame || generation != frame->generation || MapDeviceRuntime::IsDeathEscapeInFlight()) return;
        Drop(*frame, std::vector<Kind>(count, created), position, infinitePickup, extraChancePct, rangeIncPct);
    }

    std::optional<Kind> Consume(Kind wanted, double skillKeepPct, std::uint64_t generation)
    {
        const auto frame = Current();
        if (!frame || generation != frame->generation) return {};
        auto rules = frame->stats->infusionRules;
        rules.keepChancePct += std::max(0.0, skillKeepPct);
        std::optional<Kind> used;
        {
            std::scoped_lock lock(g_mutex);
            Sync(*frame);
            used = g_state.infusions.Consume(wanted, g_state.clock, rules, Roll);
        }
        if (used) {
            PassiveRuntime::RecordInfusionConsumed(*frame->stats, generation);
            SkillCues::Spend(static_cast<SkillCues::Spent>(static_cast<std::size_t>(SkillCues::Spent::Fire) + Core::Index(*used)));
        }
        return used;
    }

    bool Holds(Kind wanted)
    {
        const auto frame = Current();
        if (!frame) return false;
        std::scoped_lock lock(g_mutex);
        return g_state.generation == frame->generation && g_state.infusions.Holds(wanted, g_state.clock, frame->stats->infusionRules);
    }

    Core::PerInfusion<std::uint8_t> Counts()
    {
        Core::PerInfusion<std::uint8_t> counts{};
        const auto frame = Current();
        if (!frame) return counts;
        std::scoped_lock lock(g_mutex);
        if (g_state.generation != frame->generation) return counts;
        for (std::size_t i = 0; i < counts.size(); ++i)
            counts[i] = g_state.infusions.Count(static_cast<Kind>(i), g_state.clock, frame->stats->infusionRules);
        return counts;
    }

    void Update(double seconds)
    {
        if (!(seconds > 0.0) || !std::isfinite(seconds)) return;
        const auto frame = Current();
        if (!frame) {
            // 문을 지나는 동안에는 3D가 잠깐 없다. 주입은 그동안 유지하고 죽었을 때만 비운다.
            if (const auto* player = RE::PlayerCharacter::GetSingleton(); player && player->IsDead()) Reset();
            return;
        }
        const auto here = frame->player->GetPosition();
        std::vector<Remnant> fresh;
        {
            std::scoped_lock lock(g_mutex);
            Sync(*frame);
            g_state.clock += seconds;
            if (g_state.drops.empty()) return;
            const auto settled = std::ranges::partition(g_state.drops, &Remnant::grounded);
            fresh.assign(settled.begin(), settled.end());
            g_state.drops.erase(settled.begin(), settled.end());
        }
        // 지형 광선·연출·전투 기록은 잠금 밖에서 한다.
        for (auto& drop : fresh) {
            if (const float ground = ProjectileRuntime::GroundZ(frame->player, drop.position); std::isfinite(ground)) drop.position.z = ground;
            drop.grounded = true;
        }

        const auto& rules = frame->stats->infusionRules;
        const auto passiveRange = frame->stats->passiveAilments.remnantRangeIncPct;
        std::vector<Remnant> visible, collected;
        {
            std::scoped_lock lock(g_mutex);
            auto& s = g_state;
            if (s.generation != frame->generation || s.scene != frame->scene) return;
            s.drops.insert(s.drops.end(), fresh.begin(), fresh.end());
            std::erase_if(s.drops, [&](Remnant& drop) {
                drop.remaining -= seconds;
                if (drop.remaining <= 0.0) return true;
                const double reach = Core::RemnantReach(kMetre, passiveRange, drop.rangeIncPct);
                const double distance = here.GetDistance(drop.position);
                // 그 종류가 가득 찼으면 줍지 않고 자리가 날 때까지 바닥에 둔다.
                if ((drop.infinitePickup || distance <= reach) && s.infusions.Collect(drop.kind, s.clock, rules, Roll)) {
                    if (drop.twice) (void)s.infusions.Collect(drop.kind, s.clock, rules, Roll);
                    collected.push_back(drop);
                    return true;
                }
                if (distance < kVisibleDistance) visible.push_back(drop);
                return false;
            });
        }
        if (!collected.empty()) PassiveRuntime::Record(Core::PassiveCondition::CollectedRemnant, frame->generation);
        for (const auto& drop : visible) {
            ModelEffects::Hold(ModelEffects::Owner::Remnant, drop.id, ModelsFor(drop.kind).lying, drop.position, drop.twice ? 1.35f : 1.0f);
            SoundEffects::Hold(SoundEffects::ForInfusion(SoundEffects::SoundCue::IdleFire, drop.kind), drop.position);
        }
        for (const auto& drop : collected) {
            ModelEffects::Play(ModelsFor(drop.kind).collected, drop.position, 0.35f, 1.0f);
            SoundEffects::Play(SoundEffects::ForInfusion(SoundEffects::SoundCue::CollectFire, drop.kind), drop.position);
        }
    }
}
