#include "PCH.h"
#include "runtime/SummonLimitRuntime.h"

#include "core/SkillBuffs.h"
#include "core/StatEngine.h"
#include "runtime/CallHook.h"
#include "runtime/MapDeviceRuntime.h"

namespace SkyrimPoE::Runtime::SummonLimitRuntime
{
    namespace
    {
        using Handler = void (*)(std::uint32_t entryPoint, RE::Actor* owner, RE::MagicItem* spell, float* value);

        Core::StatEngine* g_engine = nullptr;
        std::atomic<Handler> g_original{ nullptr };

        // 지속 시간이 있는 소환이 일시적 소환이다. 시체를 영구히 부리는 주문처럼 끝나지 않는 것은 아니다.
        bool SummonsTemporarily(const RE::MagicItem* spell)
        {
            using Archetype = RE::EffectArchetypes::ArchetypeID;
            return spell && std::ranges::any_of(spell->effects, [](const RE::Effect* effect) {
                return effect && effect->baseEffect && effect->effectItem.duration > 0 &&
                    (effect->baseEffect->HasArchetype(Archetype::kSummonCreature) || effect->baseEffect->HasArchetype(Archetype::kReanimate));
            });
        }

        void Thunk(std::uint32_t entryPoint, RE::Actor* owner, RE::MagicItem* spell, float* value)
        {
            if (const auto original = g_original.load(std::memory_order_acquire)) original(entryPoint, owner, spell, value);
            if (!value || !owner || !owner->IsPlayerRef() || !g_engine || MapDeviceRuntime::IsUninstallCleanupActive()) return;
            const auto stats = g_engine->GetSnapshot();
            const double bonus = stats ? stats->passiveAilments.temporaryMinionLimit : 0.0;
            const auto* process = owner->GetActorRuntimeData().currentProcess;
            if (!(bonus > 0.0) || !process || !process->middleHigh) return;
            const auto temporary = std::ranges::count_if(process->middleHigh->commandedActors, [](const RE::CommandedActorData& minion) {
                return minion.activeEffect && minion.activeEffect->duration > 0.0f;
            });
            *value += static_cast<float>(Core::SummonLimitBonus(bonus, SummonsTemporarily(spell), static_cast<unsigned>(temporary)));
        }
    }

    void Install(Core::StatEngine* engine)
    {
        g_engine = engine;
        const bool installed = CallHook::Install(Addresses::kAeCommandedLimitSite, Addresses::kAeHandleEntryPointId, g_original, Handler{ &Thunk });
        SKSE::log::info("SummonLimit: commanded actor limit hook {}.", installed);
    }
}
