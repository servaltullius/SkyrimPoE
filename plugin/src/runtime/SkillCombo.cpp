#include "PCH.h"
#include "runtime/SkillCombo.h"

#include "core/InputAssignment.h"
#include "core/PowerSkills.h"
#include "core/SaveRecordFormat.h"
#include "runtime/EquipmentSync.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ProxySpellRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SettingsMenu.h"
#include "runtime/UiBridge.h"

#include <atomic>
#include <format>
#include <mutex>

namespace SkyrimPoE::Runtime::SkillCombo
{
    namespace
    {
        using Input = Core::SkillInputSlot;

        Core::CommandQueue* g_queue = nullptr;
        const Core::DataPack* g_pack = nullptr;
        std::mutex g_mutex;  // 아래 넷을 지킨다
        Core::ComboKey g_key;
        Core::NextAttack g_next;
        double g_time = 0.0;
        Counts g_counts;
        // 입력 스레드가 저장 상태를 잠그지 않도록 주 갱신이 옮겨 둔다.
        std::array<std::atomic<std::uint8_t>, 2> g_slots{ Core::kUnassignedSkillSlot, Core::kUnassignedSkillSlot };

        bool Gen1()
        {
            return g_pack && g_pack->IsLoaded() && g_pack->Generation() == 1 && SaveLoad::WorldGemGeneration() == 1 && ModState::AllowsGameplay() &&
                !MapDeviceRuntime::IsUninstallCleanupActive();
        }

        // 싸울 수 있고 화면을 가린 것이 없다.
        bool CanFight()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            const auto* controls = RE::ControlMap::GetSingleton();
            return player && player->Is3DLoaded() && !player->IsDead() && !player->IsInKillMove() && !player->IsInRagdollState() && ui && !ui->GameIsPaused() &&
                controls && controls->IsFightingControlsEnabled() && !UiBridge::IsPanelOpen() && !SettingsMenu::IsBlockingInput();
        }

        // 포효 키에 장착한 우리 파워의 칸. 아무것도 장착하지 않았으면 칸이 없고, 진짜 포효나 다른 모드의 파워면 값이 없다.
        struct Equipped
        {
            std::optional<std::uint8_t> slot;
        };
        std::optional<Equipped> EquippedPower()
        {
            const auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player) return {};
            const auto* selected = player->GetActorRuntimeData().selectedPower;
            if (!selected) return Equipped{};
            const auto slot = ProxySpellRuntime::PowerSlotOf(selected);
            return slot ? std::optional(Equipped{ slot }) : std::nullopt;
        }

        void UsePower(std::uint8_t slot)
        {
            if (CanFight()) (void)ProxySpellRuntime::UsePowerSlot(slot);
        }

        // 공격이나 활의 젬은 누른다고 바로 나가지 않는다. 다음 공격 한 번을 맡는다.
        void Choose(const PersistentState& state, std::uint8_t slot)
        {
            const auto& gem = state.slots[slot].gem;
            const auto input = Core::AttackInputOf(gem.gemId, g_pack);
            if (!input) return;
            const auto name = ProxySpellRuntime::GemName(gem.gemId);
            {
                std::scoped_lock lock(g_mutex);
                if (g_next.Waiting() && g_next.Waiting()->slot == slot) {
                    g_next.Forget();
                    RE::SendHUDMessage::ShowHUDMessage(std::format(POE_MOD_TITLE ": {} 준비를 그만둡니다.", name).c_str());
                    return;
                }
            }
            // 왼손에만 맞는 무기를 들어도 그 손의 공격으로 나간다.
            auto trial = state.inputAssignments;
            trial[static_cast<std::size_t>(*input)] = slot;
            const auto fits = [&](bool leftHand) {
                return Core::ResolveInput(trial, state.slots, *input, EquipmentSync::ClassifyHeldWeapon(RE::PlayerCharacter::GetSingleton(), leftHand),
                    {}, *g_pack).disabledReason != Core::InputDisabledReason::WeaponMismatch;
            };
            if (!fits(false) && (*input == Input::BowRelease || !fits(true))) {
                RE::SendHUDMessage::ShowHUDMessage(std::format(POE_MOD_TITLE ": {}에 맞는 무기를 들어야 합니다.", name).c_str());
                return;
            }
            {
                std::scoped_lock lock(g_mutex);
                g_next.Choose({ *input, slot, gem.instanceId });
                ++g_counts.chosen;
                SKSE::log::info("SkillCombo: 다음 공격을 칸 {}에 맡김(입력 {}, {:.2f}초).", slot + 1, static_cast<int>(*input), g_time);
            }
            const char* word = *input == Input::BowRelease ? "발사" : *input == Input::PowerAttack ? "강공격" : "공격";
            RE::SendHUDMessage::ShowHUDMessage(std::format(POE_MOD_TITLE ": 다음 {}은 {}", word, name).c_str());
        }

        void Fire(Core::ComboSide side)
        {
            if (!Gen1() || !CanFight()) return;
            const auto state = SaveLoad::GetStateCopy();
            const auto slot = state.inputAssignments[static_cast<std::size_t>(Core::kComboInputs[static_cast<std::size_t>(side)])];
            if (slot >= state.slots.size() || !state.slots[slot].occupied) return;
            if (Core::PowerKindOf(state.slots[slot].gem.gemId) != Core::PowerKind::None) UsePower(slot);
            else Choose(state, slot);
        }

        template <class F>
        void Later(F&& work)
        {
            if (g_queue) g_queue->EnqueueForGeneration(g_queue->CurrentGeneration(), std::forward<F>(work));
        }

        bool Handle(const RE::ButtonEvent& button, std::string_view name)
        {
            const auto* events = RE::UserEvents::GetSingleton();
            const auto* controls = RE::ControlMap::GetSingleton();
            if (!events || !controls) return false;
            const auto device = button.GetDevice();
            const auto is = [&](const RE::BSFixedString& action) {
                if (!name.empty()) return name == std::string_view(action.c_str());
                const auto mapped = controls->GetMappedKey(action, device);
                return mapped != RE::ControlMap::kInvalid && mapped == button.GetIDCode();
            };
            const bool pressed = button.IsPressed(), first = button.IsDown();
            if (is(events->shout)) {
                // 누르기 시작할 때만 지금 쓸 수 있는지 본다.
                const auto equipped = first ? EquippedPower() : std::nullopt;
                const bool ready = first && InUse() && equipped && Gen1() && CanFight();
                std::scoped_lock lock(g_mutex);
                const auto result = g_key.Shout(pressed, first, ready);
                if (result.solo) {
                    ++g_counts.solo;
                    Later([] {
                        if (const auto now = EquippedPower(); now && now->slot) UsePower(*now->slot);
                    });
                }
                return result.hide;
            }
            for (const auto side : { Core::ComboSide::Left, Core::ComboSide::Right }) {
                if (!is(side == Core::ComboSide::Left ? events->leftAttack : events->rightAttack)) continue;
                const bool assigned = g_slots[static_cast<std::size_t>(side)].load(std::memory_order_acquire) != Core::kUnassignedSkillSlot;
                std::scoped_lock lock(g_mutex);
                const auto result = g_key.Attack(side, pressed, first, assigned);
                if (result.fire) {
                    ++(side == Core::ComboSide::Left ? g_counts.left : g_counts.right);
                    Later([side] { Fire(side); });
                }
                return result.hide;
            }
            return false;
        }
    }

    void Install(Core::CommandQueue* queue, const Core::DataPack* pack)
    {
        g_queue = queue;
        g_pack = pack;
    }

    bool InUse()
    {
        return std::ranges::any_of(g_slots, [](const auto& slot) { return slot.load(std::memory_order_acquire) != Core::kUnassignedSkillSlot; });
    }

    bool Hide(const RE::InputEvent& event)
    {
        const auto* button = event.AsButtonEvent();
        return button && Handle(*button, {});
    }

    Core::InputAssignments Chosen(const Core::InputAssignments& assignments)
    {
        std::scoped_lock lock(g_mutex);
        return g_next.Apply(assignments);
    }

    bool Claims(Input input)
    {
        std::scoped_lock lock(g_mutex);
        return g_next.Claims(input);
    }

    bool Reserves(Input input)
    {
        std::scoped_lock lock(g_mutex);
        return g_next.Claims(input) || g_next.Waits(input);
    }

    void OnAttack(Input input)
    {
        std::scoped_lock lock(g_mutex);
        if (!g_next.Start(input, g_time)) return;
        ++g_counts.used;
        SKSE::log::info("SkillCombo: 지정한 스킬로 공격을 시작함(입력 {}, {:.2f}초).", static_cast<int>(input), g_time);
    }

    Shot TakeShot(const Core::InputAssignments& assignments)
    {
        std::scoped_lock lock(g_mutex);
        Shot shot{ .assignments = g_next.Apply(assignments) };
        g_counts.shotSlot = Core::kUnassignedSkillSlot;
        if (g_next.TakeShot()) {
            shot.chosen = true;
            ++g_counts.used;
        }
        return shot;
    }

    void NoteShotForTest(std::uint8_t slot)
    {
        std::scoped_lock lock(g_mutex);
        g_counts.shotSlot = slot;
    }

    void Update(double dt)
    {
        const bool active = Gen1();
        const auto state = active ? SaveLoad::GetStateCopy() : PersistentState{};
        for (std::size_t i = 0; i < g_slots.size(); ++i) {
            const auto slot = active ? state.inputAssignments[static_cast<std::size_t>(Core::kComboInputs[i])] : Core::kUnassignedSkillSlot;
            g_slots[i].store(slot < state.slots.size() && state.slots[slot].occupied ? slot : Core::kUnassignedSkillSlot, std::memory_order_release);
        }
        if (InUse()) UiBridge::EnsureInputHook();
        const bool fighting = active && CanFight();
        const auto* player = RE::PlayerCharacter::GetSingleton();
        const auto* actor = player ? player->AsActorState() : nullptr;
        const bool attacking = actor && actor->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone;
        std::scoped_lock lock(g_mutex);
        g_time += dt;
        if (!fighting) g_key.Cancel();
        g_next.Expire(g_time, attacking);
        // 그사이 젬을 바꿨으면 지정도 없던 일로 한다.
        g_next.Keep([&](const Core::NextAttack::Pick& pick) {
            return active && pick.slot < state.slots.size() && state.slots[pick.slot].occupied && state.slots[pick.slot].gem.instanceId == pick.instance;
        });
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        g_key.Reset();
        g_next.Clear();
        for (auto& slot : g_slots) slot.store(Core::kUnassignedSkillSlot, std::memory_order_release);
    }

    bool FeedForTest(const RE::BSFixedString& name, bool pressed, float heldSec)
    {
        auto* event = RE::ButtonEvent::Create(RE::INPUT_DEVICE::kKeyboard, name, 0, pressed ? 1.0f : 0.0f, heldSec);
        if (!event) return false;
        const bool hidden = Handle(*event, name.c_str());
        RE::free(event);
        return hidden;
    }

    Counts CountsForTest()
    {
        std::scoped_lock lock(g_mutex);
        return g_counts;
    }
}
