#include "PCH.h"
#include "runtime/MeleeProbe.h"

#include "runtime/MainUpdateHook.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/SkillExecution.h"

#include <atomic>
#include <chrono>
#include <format>
#include <mutex>

namespace SkyrimPoE::Runtime::MeleeProbe
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        // 탐침 한 번에 남길 기록 상한. 그래프 이벤트가 많아도 로그가 터지지 않게 한다.
        constexpr std::size_t kMaxEntries = 4000;

        // 매 프레임 오는 다른 모드의 그래프 이벤트(낙하산·SCAR 더미 갱신 등). 공격 신호와 무관해 기록을 채우기만 한다.
        bool IsNoiseEvent(std::string_view name)
        {
            constexpr std::array<std::string_view, 8> kNoise{ "EndPara", "SCAR_UpdateDummy", "Pie", "CPR", "FootScuffLeft",
                "FootScuffRight", "Collision_WeightResetEnd", "Collision_PitchEnd" };
            return std::ranges::find(kNoise, name) != kNoise.end();
        }

        std::atomic<bool> g_active{ false };
        std::mutex g_mutex;
        std::vector<Entry> g_entries;
        std::size_t g_dropped = 0;
        Clock::time_point g_start{};
        std::uint32_t g_mainThreadId = 0;

        void Push(std::string_view kind, std::string text)
        {
            if (!g_active.load(std::memory_order_acquire)) {
                return;
            }
            const auto tid = REX::W32::GetCurrentThreadId();
            Entry entry{
                .frame = MainUpdateHook::EngineFrameCount(),
                .ms = std::chrono::duration<double, std::milli>(Clock::now() - g_start).count(),
                .threadId = tid,
                .mainThread = tid == g_mainThreadId,
                .kind = std::string(kind),
                .text = std::move(text),
            };
            std::scoped_lock lock(g_mutex);
            if (g_entries.size() >= kMaxEntries) {
                ++g_dropped;
                return;
            }
            g_entries.push_back(std::move(entry));
        }

        std::string DescribeAttackData(const RE::BGSAttackData* data)
        {
            if (!data) {
                return "attackData 없음";
            }
            using Flag = RE::AttackData::AttackFlag;
            const auto flags = data->data.flags;
            return std::format("attackData '{}' 플래그 0x{:X}(강공격 {}·배시 {}·돌진 {}·회전 {}·연속 {}) 피해배율 {:.2f}",
                data->event.c_str() ? data->event.c_str() : "", static_cast<std::uint32_t>(flags.underlying()),
                flags.any(Flag::kPowerAttack), flags.any(Flag::kBashAttack), flags.any(Flag::kChargeAttack),
                flags.any(Flag::kRotatingAttack), flags.any(Flag::kContinuousAttack), data->data.damageMult);
        }

        std::string DescribePlayerAttackState()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) {
                return "플레이어 없음";
            }
            const auto* state = player->AsActorState();
            const auto attackState = state ? static_cast<int>(state->GetAttackState()) : -1;
            const auto* process = player->GetActorRuntimeData().currentProcess;
            const auto* high = process ? process->high : nullptr;
            const auto* values = player->AsActorValueOwner();
            const float stamina = values ? values->GetActorValue(RE::ActorValue::kStamina) : -1.0f;
            return std::format("기력 {:.1f}, 공격 상태 {}, {}", stamina, attackState,
                high ? DescribeAttackData(high->attackData.get()) : "high 없음");
        }

        class GraphSink final : public RE::BSTEventSink<RE::BSAnimationGraphEvent>
        {
        public:
            static GraphSink& Get()
            {
                static GraphSink sink;
                return sink;
            }

            RE::BSEventNotifyControl ProcessEvent(const RE::BSAnimationGraphEvent* a_event,
                RE::BSTEventSource<RE::BSAnimationGraphEvent>*) override
            {
                if (a_event && g_active.load(std::memory_order_acquire) &&
                    !IsNoiseEvent(a_event->tag.c_str() ? std::string_view(a_event->tag.c_str()) : std::string_view{})) {
                    Push("graph-out", std::format("'{}' payload '{}'", a_event->tag.c_str() ? a_event->tag.c_str() : "",
                        a_event->payload.c_str() ? a_event->payload.c_str() : ""));
                }
                return RE::BSEventNotifyControl::kContinue;
            }
        };

        class ActionSink final : public RE::BSTEventSink<SKSE::ActionEvent>
        {
        public:
            static ActionSink& Get()
            {
                static ActionSink sink;
                return sink;
            }

            RE::BSEventNotifyControl ProcessEvent(const SKSE::ActionEvent* a_event,
                RE::BSTEventSource<SKSE::ActionEvent>*) override
            {
                if (!a_event || !g_active.load(std::memory_order_acquire) || !a_event->actor || !a_event->actor->IsPlayerRef()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                Push("action", std::format("종류 {} 손 {} 폼 {:08X}, {}", static_cast<int>(a_event->type.get()),
                    static_cast<int>(a_event->slot.get()), a_event->sourceForm ? a_event->sourceForm->GetFormID() : 0u,
                    DescribePlayerAttackState()));
                return RE::BSEventNotifyControl::kContinue;
            }
        };
    }

    bool Active() noexcept
    {
        return g_active.load(std::memory_order_acquire);
    }

    void Begin(RE::PlayerCharacter* player)
    {
        {
            std::scoped_lock lock(g_mutex);
            g_entries.clear();
            g_dropped = 0;
        }
        g_start = Clock::now();
        g_mainThreadId = REX::W32::GetCurrentThreadId();
        if (player) {
            player->AddAnimationGraphEventSink(&GraphSink::Get());
        }
        if (auto* actions = SKSE::GetActionEventSource()) {
            actions->AddEventSink(&ActionSink::Get());
        }
        g_active.store(true, std::memory_order_release);
        Push("begin", std::format("주 스레드 {}, ActionEvent 원천 {}, {}", g_mainThreadId,
            SKSE::GetActionEventSource() != nullptr, DescribeAttackBindings()));
    }

    std::vector<Entry> End(RE::PlayerCharacter* player)
    {
        g_active.store(false, std::memory_order_release);
        if (player) {
            player->RemoveAnimationGraphEventSink(&GraphSink::Get());
        }
        if (auto* actions = SKSE::GetActionEventSource()) {
            actions->RemoveEventSink(&ActionSink::Get());
        }
        std::scoped_lock lock(g_mutex);
        auto out = std::move(g_entries);
        g_entries.clear();
        if (g_dropped != 0) {
            out.push_back({ .kind = "dropped", .text = std::format("기록 상한 {}을 넘어 {}건 버림", kMaxEntries, g_dropped) });
        }
        return out;
    }

    void Mark(std::string_view label)
    {
        Push("mark", std::format("{} | {}", label, DescribePlayerAttackState()));
    }

    void RecordNotify(std::string_view eventName, bool result, bool fromPlugin)
    {
        if (!Active() || IsNoiseEvent(eventName)) {
            return;
        }
        Push("graph-in", std::format("'{}' 결과 {}{} | {}", eventName, result, fromPlugin ? " (플러그인이 보냄)" : "",
            DescribePlayerAttackState()));
    }

    void RecordHit(std::size_t siteIdx, RE::Actor* target, const RE::HitData* hit)
    {
        if (!Active() || !hit) {
            return;
        }
        const auto aggressor = hit->aggressor.get();
        if (!aggressor || !aggressor->IsPlayerRef()) {
            return;
        }
        Push("hit", std::format("자리 {} 대상 {:08X} 무기 {:08X} 피해 {:.1f} HitData 플래그 0x{:X}(왼손 추정은 attackData로) | 물리 {:.2f}, 막음 {:.2f}, 저항 {:.2f}, 생명 배율 {:.2f} | {}", siteIdx,
            target ? target->GetFormID() : 0u, hit->weapon ? hit->weapon->GetFormID() : 0u, hit->totalDamage,
            static_cast<std::uint32_t>(hit->flags.underlying()), hit->physicalDamage, hit->percentBlocked,
            hit->resistedPhysicalDamage, hit->bonusHealthDamageMult, DescribeAttackData(hit->attackData.get())));
    }

    void RecordHitOut(std::size_t siteIdx, const RE::HitData* hit)
    {
        if (!Active() || !hit) {
            return;
        }
        const auto aggressor = hit->aggressor.get();
        if (aggressor && aggressor->IsPlayerRef()) {
            Push("hit-out", std::format("자리 {} 피해 {:.3f}, 작업 큐 {}", siteIdx, hit->totalDamage, RE::TaskQueueInterface::ShouldUseTaskQueue()));
        }
    }

    void RecordOffer(std::string_view eventName, bool offered)
    {
        const auto* player = Active() ? RE::PlayerCharacter::GetSingleton() : nullptr;
        if (!player) {
            return;
        }
        const auto* controls = RE::ControlMap::GetSingleton();
        Push("offer", std::format("'{}' 회오리바람 후보 {} | 막기 {}, 전투 조작 {}, 이동 조작 {}, 매지카 {:.1f}, {}", eventName, offered,
            player->IsBlocking(), controls && controls->IsFightingControlsEnabled(), controls && controls->IsMovementControlsEnabled(),
            player->AsActorValueOwner()->GetActorValue(RE::ActorValue::kMagicka), DescribePlayerAttackState()));
    }

    void RecordMove(float deltaSec, const RE::NiPoint2& wanted, const RE::NiPoint3& given, bool buttonHeld, bool steering, bool spinning)
    {
        if (!Active() || (wanted.x == 0.0f && wanted.y == 0.0f && given.x == 0.0f && given.y == 0.0f)) {
            return;
        }
        Push("move", std::format("{:.1f}ms 동작 {:.2f},{:.2f} → 내보냄 {:.2f},{:.2f} | 버튼 {}, 이동 의사 {}, 회전 {}", deltaSec * 1000.0f, wanted.x,
            wanted.y, given.x, given.y, buttonHeld, steering, spinning));
    }

    void RecordSpin(RE::PlayerCharacter& player, float radius, std::size_t targets)
    {
        if (!Active()) {
            return;
        }
        RE::NiPointer<RE::Actor> nearest;
        const auto away = [&](const RE::Actor& actor) { return actor.GetPosition().GetDistance(player.GetPosition()); };
        if (const auto* lists = RE::ProcessLists::GetSingleton()) {
            for (const auto& handle : lists->highActorHandles) {
                if (auto actor = handle.get(); actor && !actor->IsPlayerRef() && (!nearest || away(*actor) < away(*nearest))) nearest = std::move(actor);
            }
        }
        const auto* state = nearest ? nearest->AsActorState() : nullptr;
        Push("spin", std::format("반경 {:.0f} 안의 적 {}. 가장 가까운 액터 {}", radius, targets, !nearest ? std::string("없음") :
            std::format("{:08X}: 거리 {:.0f}, 몸까지 {:.0f}, 높이 차 {:.0f}, 죽음 {}, 3D {}, 유령 {}, 킬무브 {}, 아군 {}, 적대 {}, AI {}, 넘어짐 {}", nearest->GetFormID(), away(*nearest), ProjectileGeometry::DistanceToBody(player.GetPosition(), nearest.get()),
                nearest->GetPositionZ() - player.GetPositionZ(), nearest->IsDead(), nearest->Is3DLoaded(), nearest->IsGhost(), nearest->IsInKillMove(),
                SkillExecution::IsAllyOfPlayer(&player, nearest.get()), nearest->IsHostileToActor(&player), nearest->IsAIEnabled(),
                state ? static_cast<int>(state->GetKnockState()) : -1)));
    }

    void RecordSpinDamage(const RE::Actor& target, double damage, float healthBefore, float healthAfter)
    {
        if (Active()) {
            Push("spin-hit", std::format("{:08X}에게 {:.3f}, 생명 {:.3f}→{:.3f}", target.GetFormID(), damage, healthBefore, healthAfter));
        }
    }

    int SendAttackButton(bool right, float value, float heldSec)
    {
        const auto* userEvents = RE::UserEvents::GetSingleton();
        return userEvents ? SendButton(right ? userEvents->rightAttack : userEvents->leftAttack, value, heldSec) : 0;
    }

    int SendButton(const RE::BSFixedString& name, float value, float heldSec)
    {
        auto* devices = RE::BSInputDeviceManager::GetSingleton();
        auto* controls = RE::ControlMap::GetSingleton();
        if (!devices || !controls) {
            return 0;
        }
        const auto mouseKey = controls->GetMappedKey(name.c_str(), RE::INPUT_DEVICE::kMouse);
        const auto keyboardKey = controls->GetMappedKey(name.c_str(), RE::INPUT_DEVICE::kKeyboard);
        const bool useMouse = mouseKey != RE::ControlMap::kInvalid;
        const auto device = useMouse ? RE::INPUT_DEVICE::kMouse : RE::INPUT_DEVICE::kKeyboard;
        const auto code = useMouse ? mouseKey : keyboardKey;
        if (code == RE::ControlMap::kInvalid) {
            return 0;
        }
        auto* event = RE::ButtonEvent::Create(device, name, code, value, heldSec);
        if (!event) {
            return 0;
        }
        // 누르는 중 이벤트는 매 틱 오므로 누름·뗌만 남긴다.
        if (value == 0.0f || heldSec == 0.0f) Push("send", std::format("{} 버튼 장치 {} 코드 {} 값 {:.0f} 누른 시간 {:.2f}", name.c_str(),
            static_cast<int>(device), code, value, heldSec));
        RE::InputEvent* head = event;
        devices->SendEvent(&head);
        RE::free(event);
        return 1;
    }

    std::string DescribeAttackBindings()
    {
        auto* userEvents = RE::UserEvents::GetSingleton();
        auto* controls = RE::ControlMap::GetSingleton();
        if (!userEvents || !controls) {
            return "키 매핑 없음";
        }
        const auto describe = [&](const RE::BSFixedString& name) {
            return std::format("'{}' 마우스 {} 키보드 {} 패드 {}", name.c_str() ? name.c_str() : "",
                controls->GetMappedKey(name.c_str(), RE::INPUT_DEVICE::kMouse),
                controls->GetMappedKey(name.c_str(), RE::INPUT_DEVICE::kKeyboard),
                controls->GetMappedKey(name.c_str(), RE::INPUT_DEVICE::kGamepad));
        };
        return std::format("{}; {}", describe(userEvents->rightAttack), describe(userEvents->leftAttack));
    }
}
