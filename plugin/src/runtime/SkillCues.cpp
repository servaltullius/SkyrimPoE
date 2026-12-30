#include "runtime/SkillCues.h"

#include "core/BuffShow.h"
#include "runtime/ModelEffects.h"
#include "runtime/SoundEffects.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <map>
#include <mutex>
#include <vector>

namespace SkyrimPoE::Runtime::SkillCues
{
    namespace
    {
        constexpr std::size_t kSpentCount = static_cast<std::size_t>(Spent::Count);
        constexpr std::size_t kSignCount = static_cast<std::size_t>(Sign::Count);
        static_assert(std::size(ModelEffects::kSpend) == kSpentCount);
        constexpr std::array<const char*, kSignCount> kSignModels{ ModelEffects::kSignCull, ModelEffects::kSignParry,
            ModelEffects::kSignGrasp, ModelEffects::kSignPrey, ModelEffects::kSignSense };

        constexpr std::array<const char*, static_cast<std::size_t>(Coat::Count)> kCoatModels{ ModelEffects::kEmberCoat,
            ModelEffects::kOilCoat, ModelEffects::kDrenched };

        // 같은 자원을 잇달아 쓸 때 한 번으로 보이는 간격
        constexpr double kSpendApartSec = 0.25;
        constexpr float kSpendScale = 0.9f;
        constexpr double kSignLeaseSec = 0.35;
        constexpr float kSignScale = 0.55f, kSignLift = 16.0f, kSignApart = 27.0f, kSignRange = 2500.0f;

        std::array<std::atomic_bool, kSpentCount> g_spent{};
        std::atomic_bool g_glory{};
        std::mutex g_shatterMutex;
        std::vector<RE::ActorHandle> g_shattered;
        std::atomic<unsigned> g_shatteredCount{};
        constexpr std::size_t kMostShattered = 8;
        std::atomic_bool g_reset{};

        struct Marked
        {
            RE::ActorHandle actor;
            std::array<double, kSignCount> left{};
            std::array<float, kSignCount> scale{};
        };
        // 아래는 주 갱신에서만 쓴다.
        std::array<double, kSpentCount> g_spendWait{};
        std::map<RE::FormID, Marked> g_marked;

        void ShowSpent(RE::PlayerCharacter& player, double seconds)
        {
            for (std::size_t i = 0; i < kSpentCount; ++i) {
                g_spendWait[i] = std::max(0.0, g_spendWait[i] - seconds);
                if (!g_spent[i].load() || g_spendWait[i] > 0.0) continue;
                g_spent[i].store(false);
                g_spendWait[i] = kSpendApartSec;
                const float chest = ModelEffects::ChestHeight(player);
                ModelEffects::PlayOnPlayer(ModelEffects::kSpend[i], chest, kSpendScale * player.GetScale(), Core::kSpendSec);
                SoundEffects::Play(i < static_cast<std::size_t>(Spent::Fire) ? Core::SoundCue::ChargeSpend : Core::SoundCue::InfuseSpend,
                    player.GetPosition());
            }
            if (g_glory.exchange(false)) {
                ModelEffects::PlayOnPlayer(ModelEffects::kGloryReady, 0.0f, player.GetScale(), Core::kGloryReadySec);
                SoundEffects::Play(Core::SoundCue::GloryReady, player.GetPosition());
            }
        }

        // 부서진 판금이 세 쪽으로 튀어 나간다. 때릴 때마다 나는 방어구 파괴자의 한 방과 가려진다.
        void ShowShattered()
        {
            std::vector<RE::ActorHandle> shattered;
            {
                std::scoped_lock lock(g_shatterMutex);
                shattered.swap(g_shattered);
            }
            for (const auto& handle : shattered) {
                const auto actor = handle.get();
                if (!actor || !actor->Is3DLoaded()) continue;
                const auto chest = actor->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ModelEffects::ChestHeight(*actor) };
                for (const float turn : { 0.0f, 2.1f, 4.2f })
                    ModelEffects::Play(ModelEffects::kBreakerHit, chest, 1.15f * actor->GetScale(), Core::kBreakerHitSec,
                        { std::sin(turn), std::cos(turn), 0.0f });
                SoundEffects::Play(Core::SoundCue::ArmourBreak, actor->GetPosition());
                g_shatteredCount.fetch_add(1, std::memory_order_relaxed);
            }
        }

        void ShowSigns(const RE::PlayerCharacter& player, double seconds)
        {
            std::erase_if(g_marked, [&](auto& entry) {
                auto& [id, marked] = entry;
                for (auto& left : marked.left) left -= seconds;
                const auto actor = marked.actor.get();
                return !actor || actor->IsDead() || !actor->Is3DLoaded() ||
                    std::ranges::none_of(marked.left, [](double left) { return left > 0.0; });
            });
            for (const auto& [id, marked] : g_marked) {
                const auto actor = marked.actor.get();
                const auto at = actor->GetPosition();
                if (at.GetDistance(player.GetPosition()) > kSignRange) continue;
                float lift = actor->GetHeight() + kSignLift;
                for (std::size_t i = 0; i < kSignCount; ++i) {
                    if (!(marked.left[i] > 0.0)) continue;
                    ModelEffects::Hold(ModelEffects::Owner::Sign, static_cast<std::uint64_t>(i) << 32 | id, kSignModels[i],
                        at + RE::NiPoint3{ 0.0f, 0.0f, lift }, kSignScale * marked.scale[i]);
                    lift += kSignApart * marked.scale[i];
                }
            }
        }
    }

    void Spend(Spent kind) noexcept
    {
        if (kind < Spent::Count) g_spent[static_cast<std::size_t>(kind)].store(true);
    }

    void GloryReady() noexcept { g_glory.store(true); }

    void Shatter(RE::Actor& enemy) noexcept
    {
        const auto handle = enemy.GetHandle();
        std::scoped_lock lock(g_shatterMutex);
        if (g_shattered.size() < kMostShattered && std::ranges::find(g_shattered, handle) == g_shattered.end())
            g_shattered.push_back(handle);
    }

    unsigned ShatteredForTest() noexcept { return g_shatteredCount.load(std::memory_order_relaxed); }

    void Cover(Coat coat, const RE::Actor& enemy)
    {
        if (coat >= Coat::Count) return;
        const auto index = static_cast<std::uint64_t>(coat);
        ModelEffects::Hold(ModelEffects::Owner::Status, 1ULL << 63 | index << 32 | enemy.GetFormID(), kCoatModels[index],
            enemy.GetPosition(), enemy.GetScale());
    }

    void Mark(Sign sign, RE::Actor& enemy, float scale)
    {
        if (sign >= Sign::Count || !(scale > 0.0f)) return;
        auto& marked = g_marked[enemy.GetFormID()];
        marked.actor = enemy.GetHandle();
        marked.left[static_cast<std::size_t>(sign)] = kSignLeaseSec;
        marked.scale[static_cast<std::size_t>(sign)] = scale;
    }

    void Wear(Body body, const char* model, float height, float scale, float yaw, std::uint32_t index)
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || body >= Body::Count) return;
        ModelEffects::Hold(ModelEffects::Owner::Status, static_cast<std::uint64_t>(body) << 32 | index, model,
            player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, height * player->GetScale() }, scale * player->GetScale(), yaw);
    }

    void WearRage(double rage, double maximum)
    {
        if (!(maximum > 0.0)) return;
        const double full = std::clamp(rage / maximum, 0.0, 1.0);
        if (full * 3.0 >= 1.0) Wear(Body::Rage, ModelEffects::kRageAura, 0.0f, static_cast<float>(0.6 + 0.4 * full));
    }

    void Update(double seconds, bool paused)
    {
        if (g_reset.exchange(false)) {
            g_marked.clear();
            g_spendWait = {};
        }
        if (paused) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->Is3DLoaded() || player->IsDead()) {
            Reset();
            return;
        }
        ShowSpent(*player, seconds);
        ShowShattered();
        ShowSigns(*player, seconds);
    }

    void Reset() noexcept
    {
        for (auto& spent : g_spent) spent.store(false);
        g_glory.store(false);
        {
            std::scoped_lock lock(g_shatterMutex);
            g_shattered.clear();
        }
        g_reset.store(true);
    }
}
