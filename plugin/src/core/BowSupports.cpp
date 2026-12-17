#include "core/BowSupports.h"
#include "core/BowShotState.h"

#include <algorithm>
#include <format>

namespace SkyrimPoE::Core
{
    namespace
    {
        unsigned Flag(std::string_view id)
        {
            for (unsigned i = 0; i < kBowSupports.size(); ++i)
                if (id == kBowSupports[i]) return 1u << i;
            return 0;
        }

        BowSupportOption Preview(SkillSlot slot, const BowSupportBag& bag, const DataPack& pack,
            const StatSnapshot* requirements, unsigned current, unsigned selection)
        {
            auto& children = slot.gem.socketedGems;
            std::erase_if(children, [&](const GemInstance& g) { return Flag(g.gemId) & ~selection; });
            for (unsigned i = 0; i < kBowSupports.size(); ++i) {
                if (!((selection & ~current) & (1u << i))) continue;
                if (!bag[i]) return { "가방에 필요한 보조 젬이 없습니다." };
                const auto id = kBowSupports[i];
                const auto check = GemTransaction::EvaluateSupportForSlot(slot, id, pack, 1, true);
                if (!check.ok) return { check.reason };
                children.push_back({ .gemId = std::string(id), .socketCount = 0 });
            }
            const auto aug = ComputeNativeAttackAugment(slot, pack, 1, {}, requirements);
            BowSupportOption option;
            for (const auto& row : aug.supportRows) {
                if (!row.applied && Flag(row.gemId)) option.reason = row.reason.empty() ? "적용할 수 없는 보조 젬입니다." : row.reason;
            }
            option.arrows = 1u + aug.additionalProjectiles;
            option.pierces = aug.pierceCount;
            // The quick comparison is for a plain physical bow, before character bonuses.
            const double physical = 1.0 + aug.supportDamage.gainAsPhysicalPct / 100.0;
            option.first = BowSupportScale(aug, false, false) * physical;
            if (option.pierces) option.afterPierce = BowSupportScale(aug, false, true) * physical;
            return option;
        }
    }

    BowSupportMenu CompareBowSupports(const SkillSlot& slot, const BowSupportBag& bag,
        const DataPack& pack, const StatSnapshot* requirements, std::uint64_t generation)
    {
        BowSupportMenu menu;
        if (!slot.occupied || !slot.gem.instanceId || slot.gem.socketedGems.size() > slot.gem.socketCount ||
            ParseAttackBindingId(slot.gem.gemId) != NativeAttackKind::BowShot) return menu;
        // JS의 정수 정밀도에 의존하지 않는다. 다른 칸이나 보관함을 바꿔도 이 견적은 유지된다.
        menu.revision = std::format("{}:{}:{}:{}", generation, slot.slotIndex, slot.gem.instanceId, slot.gem.socketCount);
        for (const auto& child : slot.gem.socketedGems) {
            // 손상된 중복 연결은 일반 소켓 화면에서 개별적으로 정리할 수 있게 둔다.
            if (menu.current & Flag(child.gemId)) return {};
            menu.current |= Flag(child.gemId);
            menu.revision += std::format("/{}:{}", child.instanceId, child.gemId);
        }
        for (const auto& src : bag) {
            menu.revision += src ? std::format("|{}:{}:{}", src->key.ownerFormId, src->key.uniqueId, src->instanceId) : "|-";
        }
        for (unsigned i = 0; i < menu.options.size(); ++i)
            menu.options[i] = Preview(slot, bag, pack, requirements, menu.current, i);
        return menu;
    }

    GemTransactionResult ApplyBowSupports(std::array<SkillSlot, kSkillSlotCount>& slots, std::uint8_t index,
        std::uint64_t& nextId, const BowSupportBag& bag, const DataPack& pack, const StatSnapshot* requirements,
        std::uint64_t generation, std::string_view revision, unsigned selection, IGemInventoryAdapter& inventory)
    {
        if (index >= slots.size() || selection >= 4 || revision.empty()) return { false, "잘못된 활 보조 요청입니다.", {} };
        auto& slot = slots[index];
        const auto menu = CompareBowSupports(slot, bag, pack, requirements, generation);
        if (menu.revision != revision || selection == menu.current)
            return { false, "활 연결이나 가방이 바뀌었습니다. 다시 선택하세요.", {} };
        if (const auto& reason = menu.options[selection].reason; !reason.empty()) return { false, reason, {} };

        // 보관함의 최신 실물과 불변 ID까지 대조한 뒤에만 이동을 시작한다.
        for (unsigned i = 0; i < bag.size(); ++i) {
            if (!((selection & ~menu.current) & (1u << i))) continue;
            if (!bag[i]) return { false, "가방에 필요한 보조 젬이 없습니다.", {} };
            if (!bag[i]->key.IsValid()) continue;
            const auto gem = inventory.PeekTrackedGem(bag[i]->key);
            if (!gem || gem->instanceId != bag[i]->instanceId || gem->gemId != kBowSupports[i] ||
                !gem->socketedGems.empty()) return { false, "선택한 보조 젬을 가방에서 다시 확인하세요.", {} };
        }

        auto& children = slot.gem.socketedGems;
        const auto before = children;
        children.reserve(slot.gem.socketCount);
        std::vector<std::optional<InventoryItemKey>> returned(before.size());
        std::size_t added = 0;
        const auto rollback = [&](std::string message) -> GemTransactionResult {
            bool partial = false;
            for (std::size_t j = 0; j < added; ++j) {
                if (!inventory.ReturnGem(children.back())) { partial = true; break; }
                children.pop_back();
            }
            for (std::size_t j = 0; j < before.size(); ++j) {
                const auto& key = returned[j];
                if (!key) continue;
                auto restored = inventory.TakeGem(*key, before[j].gemId, 0, nextId);
                if (restored) children.insert(children.begin() + static_cast<std::ptrdiff_t>(std::min(j, children.size())), std::move(*restored));
                else partial = true;
            }
            if (partial) message = "일부 젬만 이동했습니다. 현재 연결과 가방을 확인하세요.";
            return { false, std::move(message), {}, partial };
        };

        // 먼저 뺀 젬은 반환된 실제 UID로만 복구한다. 무관한 보조의 순서와 개체는 그대로 둔다.
        const auto move = [&]() -> GemTransactionResult {
            for (std::size_t j = children.size(); j-- > 0;) {
                const auto flag = Flag(children[j].gemId);
                if (!flag || (selection & flag)) continue;
                auto result = GemTransaction::UnsocketSubGem(slots, index, -1, j, inventory, 1);
                if (!result.ok) return result;
                returned[j] = result.returnedKey;
            }
            for (unsigned i = 0; i < bag.size(); ++i) {
                if (!((selection & ~menu.current) & (1u << i))) continue;
                auto result = GemTransaction::SocketSubGem(slots, nextId, index, -1, bag[i]->key,
                    kBowSupports[i], 0, pack, inventory, 1);
                if (!result.ok) return result;
                ++added;
            }
            return { true, "활 발사의 보조 젬을 변경했습니다.", {} };
        };
        GemTransactionResult result;
        try {
            result = move();
        } catch (...) {
            result.message = "가방에서 젬을 이동하지 못했습니다.";
        }
        if (result.ok) return result;
        try {
            return rollback(std::move(result.message));
        } catch (...) {
            // 복구 중 엔진 콜백이 실패해도 이미 이동한 개체의 위치는 호출자가 저장해야 한다.
            return { false, "젬 복구가 중단됐습니다. 현재 연결과 가방을 확인하세요.", {}, true };
        }
    }
}
