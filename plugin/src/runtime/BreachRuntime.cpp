#include "PCH.h"
#include "runtime/BreachRuntime.h"

#include "core/ChayulaFlames.h"
#include "core/StatEngine.h"
#include "runtime/AutoTest.h"
#include "runtime/CombatHooks.h"
#include "runtime/FormIds.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"

#include <numbers>
#include <random>

namespace SkyrimPoE::Runtime::BreachRuntime
{
    namespace
    {
        using Rules = Core::ChayulaRules;
        using Colour = Core::FlameColour;
        constexpr double kMetre = Core::kPoe2ToSkyrimDistanceScale * 10;
        struct Area
        {
            std::uint64_t generation{};
            std::uint64_t run{};
            RE::FormID world{};
            Colour colour{};
            bool operator==(const Area&) const = default;
        };
        struct Flame
        {
            RE::NiPoint3 location;
            Colour colour;
            double remaining;
        };
        struct Frame
        {
            RE::PlayerCharacter* player;
            std::shared_ptr<const Core::StatSnapshot> stats;
            Area area;
            Rules rules;
        };

        Core::StatEngine* g_engine{};
        std::mutex g_mutex;
        struct State
        {
            Area area;
            std::vector<Flame> flames;
            Core::ChayulaFlames pool;
            double nextVisual{};
        };
        State g_state;
        std::uint64_t g_epoch{};

        double Uniform()
        {
            thread_local std::mt19937 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0.0, 1.0)(rng);
        }

        std::optional<Frame> Current()
        {
            const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
            if (!stats || stats->grantedSkills.empty()) return {};
            const auto rules = Rules::FromSnapshot(*stats);
            if (!rules || !rules->enabled || SaveLoad::WorldGemGeneration() != 1 ||
                MapDeviceRuntime::IsDeathEscapeInFlight() || MapDeviceRuntime::IsUninstallCleanupActive()) return {};
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded() || player->IsDead()) return {};
            const auto* cell = player->GetParentCell();
            const auto* world = player->GetWorldspace();
            const auto where = !cell ? 0 : !cell->IsExteriorCell() ? cell->GetFormID() : world ? world->GetFormID() : 0;
            const auto run = MapDeviceRuntime::GetActiveRunId();
            if (!where || (run && !MapDeviceRuntime::IsRunRewardable(run))) return {};
            return Frame{ player, stats, { CombatHooks::CombatGeneration(), run, where, rules->colour }, *rules };
        }

        void Sync(Area area)
        {
            {
                std::scoped_lock lock(g_mutex);
                if (area == g_state.area) return;
                ++g_epoch;
                g_state = {};
                g_state.area = area;
            }
            PassiveRuntime::ClearFlames();
            if (g_engine) g_engine->SetPurpleFlames(0, 0);
        }

        std::optional<Flame> Spawn(const Frame& frame, const RE::NiPoint3& pos)
        {
            // Sample within the client radius. A failed downward ray is never an invisible pickup.
            for (int i = 0; i < 5; ++i) {
                const double angle = Uniform() * 2 * std::numbers::pi;
                const double distance = std::sqrt(Uniform()) * frame.rules.radiusMetres * kMetre;
                RE::NiPoint3 point{ pos.x + static_cast<float>(distance * std::cos(angle)),
                    pos.y + static_cast<float>(distance * std::sin(angle)), pos.z };
                point.z = ProjectileRuntime::GroundZ(frame.player, point);
                if (std::isfinite(point.z) && std::abs(pos.z - point.z) <= kMetre)
                    return Flame{ point, frame.rules.Draw(Uniform()), frame.rules.lifetime };
            }
            return {};
        }

        void Draw(const Flame& flame)
        {
            auto loc = flame.location;
            loc.z += 20.0f;
            const auto form = flame.colour == Colour::Red ? FormIds::kVfxFireBurst :
                flame.colour == Colour::Blue ? FormIds::kVfxIceNova : FormIds::kVfxShockNova;
            SkillExecution::SpawnHarmlessVfx(loc, form, {}, 0.13f, 1.15f);
        }

        struct Result
        {
            double life{}, mana{}, bonus{};
            std::uint8_t stacks{};
            unsigned collected{};
            std::vector<Flame> visual;
        };

        Result Collect(State& state, const RE::NiPoint3& pos, const Rules& rules, double seconds)
        {
            Result result;
            const bool draw = (state.nextVisual -= seconds) <= 0;
            if (draw) state.nextVisual = 1.25;
            std::erase_if(state.flames, [&](Flame& flame) {
                flame.remaining -= seconds;
                if (flame.remaining <= 0) return true;
                const auto distance = pos.GetDistance(flame.location);
                if (distance <= rules.rangeMetres * kMetre) {
                    const auto reward = state.pool.Collect(rules, flame.colour, Uniform() * 100.0);
                    result.life = std::max(result.life, reward.lifePct);
                    result.mana = std::max(result.mana, reward.manaPct);
                    ++result.collected;
                    return true;
                }
                if (draw && distance <= rules.revealMetres * kMetre) result.visual.push_back(flame);
                return false;
            });
            result.bonus = state.pool.ExtraChaosPct();
            result.stacks = static_cast<std::uint8_t>(state.pool.Count());
            return result;
        }
    }

    void Initialize(Core::StatEngine* engine)
    {
        g_engine = engine;
        Reset();
    }

    void Reset() { Sync({}); }

    void Refresh()
    {
        const auto frame = Current();
        Sync(frame ? frame->area : Area{});
    }

    static void AdvanceFrame(double seconds, bool spawn)
    {
        if (!(seconds > 0.0) || !std::isfinite(seconds)) return;
        const auto frame = Current();
        if (!frame) return Reset();
        Sync(frame->area);
        const auto& rules = frame->rules;
        const auto pos = frame->player->GetPosition();
        unsigned due;
        std::uint64_t epoch;
        {
            std::scoped_lock lock(g_mutex);
            if (g_state.area != frame->area) return;
            epoch = g_epoch;
            due = g_state.pool.Advance(rules, seconds);
        }
        std::vector<Flame> created;
        for (unsigned i = 0; spawn && i < due; ++i) {
            const int count = Uniform() * 100.0 < rules.extraChance ? 2 : 1;
            for (int j = 0; j < count; ++j) {
                if (const auto flame = Spawn(*frame, pos)) created.push_back(*flame);
            }
        }
        Result result;
        {
            std::scoped_lock lock(g_mutex);
            if (epoch != g_epoch) return;
            for (auto& drop : created) {
                drop.remaining += seconds;
                g_state.flames.push_back(drop);
            }
            result = Collect(g_state, pos, rules, seconds);
        }
        if (frame->area.generation != CombatHooks::CombatGeneration()) return;
        if (result.collected)
            PassiveRuntime::RecordFlame(*frame->stats, result.life, result.mana, frame->area.generation);
        g_engine->SetPurpleFlames(result.stacks, result.bonus);
        for (const auto& flame : result.visual) Draw(flame);
    }

    void Update(double seconds)
    {
        AdvanceFrame(seconds, true);
    }

    bool ProbeForTest(std::string& detail)
    {
        if (!AutoTest::IsChoiceTrial() || !SaveLoad::IsTestSessionOpen()) return false;
        const auto frame = Current();
        if (!frame || frame->rules.colour != Colour::Purple) return false;
        const auto pos = frame->player->GetPosition();
        const auto& r = frame->rules;
        // The ordinary area, grant, stat snapshot and distance test run with controlled ground points.
        Reset();
        Sync(frame->area);
        const auto baseline = SaveLoad::RebuildStatSnapshot();
        if (!baseline || baseline->flameStacks || baseline->flameChaosPct) return false;
        auto nearby = pos;
        nearby.x += 140;
        auto outside = pos;
        outside.y += 160;
        {
            std::scoped_lock lock(g_mutex);
            g_state.flames.push_back({ nearby, r.Draw(0.4), r.lifetime });
            g_state.flames.push_back({ outside, r.Draw(0.9), r.lifetime });
        }
        AdvanceFrame(0.01, false);
        const auto buff = SaveLoad::RebuildStatSnapshot();
        if (!buff) return false;
        const bool applied = buff->flameStacks == 1 && buff->flameChaosPct == 14 &&
            buff->passiveAilments.extraDamage.gain[0][static_cast<std::size_t>(Core::DamageType::Chaos)] >= 14;
        std::size_t left;
        {
            std::scoped_lock lock(g_mutex);
            left = g_state.flames.size();
            g_state.flames.clear();
        }
        // Suppress new drops only. Expiry must reach the snapshot via the same path as live play.
        AdvanceFrame(7.99, false);
        const auto before = SaveLoad::RebuildStatSnapshot();
        if (!before || before->flameStacks != 1 || before->flameChaosPct != 14) return false;
        AdvanceFrame(0.01, false);
        const auto expired = SaveLoad::RebuildStatSnapshot();
        detail = std::format("1.4m·1.6m 주입, 남은 화염 {}, 보라색 {}중첩 +{}%, 8초 뒤 {}%.",
            left, buff->flameStacks, buff->flameChaosPct, expired ? expired->flameChaosPct : -1);
        return left == 1 && applied && expired && expired->flameStacks == 0 && expired->flameChaosPct == 0 &&
            expired->passiveAilments.extraDamage.gain[0][static_cast<std::size_t>(Core::DamageType::Chaos)] ==
                baseline->passiveAilments.extraDamage.gain[0][static_cast<std::size_t>(Core::DamageType::Chaos)];
    }
}
