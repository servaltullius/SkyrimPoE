#pragma once

#include "core/BowShotState.h"
#include "core/SaveGeneration.h"
#include "core/StarterChoice.h"
#include <algorithm>

namespace SkyrimPoE::Runtime
{
    // 주 갱신 스레드에서 실제 패널 거래가 성공한 순서만 기록한다. 세이브에는 넣지 않는다.
    struct Dev10Trial
    {
        enum class Step { FirstClaim, FirstLink, SecondClaim, SecondLink, Shoot, Fired };
        Step step = Step::FirstClaim;
        std::array<std::uint64_t, 2> instances{};
        std::array<std::string, 2> ids{};
        std::uint64_t binding{};
        std::uint8_t slot = Core::kUnassignedSkillSlot;
        std::uint64_t previousShot{};

        static bool Accepts(const Core::SaveGeneration& pack)
        {
            return pack.game == "poe2" && pack.contentGeneration == 1 &&
                pack.gameVersion == "1.0-dev" && !pack.buildId.empty();
        }

        // 같은 이름을 가진 다른 젬, 복제된 개체, 다른 공격의 소켓은 인정하지 않는다.
        bool Linked(const PersistentState& state, std::size_t count) const
        {
            if (!binding || slot >= state.slots.size() || !state.slots[slot].occupied || count > instances.size()) return false;
            const auto& bow = state.slots[slot].gem;
            if (state.slots[slot].slotIndex != slot || bow.instanceId != binding ||
                bow.gemId != "attack:Bow" || bow.socketedGems.size() != count)
                return false;
            for (std::size_t i = 0; i < count; ++i) {
                const auto& child = bow.socketedGems[i];
                if (child.instanceId == binding || child.instanceId != instances[i] || child.gemId != ids[i]) return false;
            }
            return true;
        }

        bool Observe(const PersistentState& state, bool link, const Core::GemInstance* inBag)
        {
            const bool first = step == Step::FirstClaim || step == Step::FirstLink;
            const unsigned index = first ? 0 : 1;
            if (step == Step::Shoot || step == Step::Fired ||
                link != (step == Step::FirstLink || step == Step::SecondLink) ||
                state.exileLevel != index + 1 || state.tree.generation != 1 ||
                !Core::ValidStarterSequence(state) || state.starterInstances.size() != index + 1 ||
                Core::NextStarterChoice(state) != 0) return false;
            const auto& id = state.starterGrantedIds[index];
            const auto instance = state.starterInstances[index];
            if ((id != "sup.Multishot1" && id != "sup.Pierce1") ||
                (!first && (ids[0] != state.starterGrantedIds[0] || instances[0] != state.starterInstances[0])))
                return false;
            if (!link) {
                if (!inBag || inBag->instanceId != instance || inBag->gemId != id ||
                    (!first && !Linked(state, 1))) return false;
                ids[index] = id;
                instances[index] = instance;
                step = first ? Step::FirstLink : Step::SecondLink;
                return true;
            }
            if (inBag || ids[index] != id || instances[index] != instance) return false;
            if (first) {
                for (const auto& candidate : state.slots) {
                    if (!candidate.occupied || candidate.gem.gemId != "attack:Bow" ||
                        candidate.gem.socketedGems.empty() ||
                        candidate.gem.socketedGems.front().instanceId != instance) continue;
                    binding = candidate.gem.instanceId;
                    slot = candidate.slotIndex;
                    break;
                }
            }
            if (!Linked(state, index + 1)) return false;
            step = first ? Step::SecondClaim : Step::Shoot;
            return true;
        }

        bool Matches(const PersistentState& state) const
        {
            if (state.tree.generation != 1 || !Core::ValidStarterSequence(state) ||
                !std::ranges::equal(instances, state.starterInstances) ||
                !std::ranges::equal(ids, state.starterGrantedIds) || !Linked(state, 2) ||
                Core::NextStarterChoice(state) != 0) return false;
            unsigned found = 0;
            const auto visit = [&](auto&& self, const Core::GemInstance& gem) -> void {
                if (gem.instanceId == binding || gem.instanceId == instances[0] || gem.instanceId == instances[1])
                    ++found;
                for (const auto& child : gem.socketedGems) self(self, child);
            };
            for (const auto& entry : state.slots) if (entry.occupied) visit(visit, entry.gem);
            return found == 3;
        }

        bool Fired(const Core::BowShotReport& shot) const
        {
            return step == Step::Shoot && shot.shotId > previousShot && shot.binding == binding &&
                shot.slot == slot && shot.primary == 1 && shot.multishot && shot.pierce &&
                !shot.volleyPending && shot.plannedExtra > 0 && shot.extra == shot.plannedExtra &&
                shot.hits > 0 && shot.pierces > 0;
        }
    };
}
