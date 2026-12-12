#include "core/StarterChoice.h"
#include "core/StatEngine.h"

#include <algorithm>
#include <format>
#include <limits>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr std::string_view kSpark = "gem.Spark";
        constexpr std::string_view kMultishot = "sup.Multishot1";
        constexpr std::string_view kPierce = "sup.Pierce1";
        constexpr std::string_view kAftershock = "sup.Aftershock1";
        constexpr std::string_view kFist = "sup.FistOfWar1";
        constexpr std::string_view kCasting = "sup.RapidCasting1";
        constexpr std::array kSupports{ kMultishot, kPierce, kAftershock, kFist, kCasting };

        bool Available(const StarterContext& ctx, const std::string& id)
        {
            const auto* def = ctx.pack.FindGem(id, 1);
            const auto* level = def ? def->GetLevel(1) : nullptr;
            return level && (id == kSpark ? GemForms::AllowsExecution(1, id) : def->isSupport) &&
                (!ctx.enforceRequirements || MeetsGemRequirements(*level, ctx.stats)) &&
                ctx.hasForm && ctx.hasForm(id);
        }

        bool Applies(SkillSlot slot, const std::string& id, const NativeSpellDescriptor* spell,
            const StarterContext& ctx)
        {
            const auto types = spell ? InferNativeSpellSkillTypes(*spell) : std::unordered_set<std::string>{};
            if (!GemTransaction::EvaluateSupportForSlot(slot, id, ctx.pack, 1, true,
                    {}, spell ? &types : nullptr).ok) return false;
            if (slot.gem.gemId == kSpark) return true;
            slot.gem.socketedGems.push_back({ .gemId = id, .socketCount = 0 });
            if (spell) {
                const auto aug = ComputeNativeSpellAugment(slot, *spell, ctx.pack, &ctx.stats, ctx.enforceRequirements);
                if (!aug.valid || aug.supportRows.empty() || !aug.supportRows.back().applied) return false;
                return id == kCasting ? aug.castSpeedMult > 1.0 : aug.additionalProjectiles > 0;
            }
            const auto aug = ComputeNativeAttackAugment(slot, ctx.pack, 1, {},
                ctx.enforceRequirements ? &ctx.stats : nullptr);
            if (aug.supportRows.empty() || !aug.supportRows.back().applied) return false;
            if (id == kAftershock) return aug.aftershockChancePct > 0;
            if (id == kFist) return aug.ancestralBoostIntervalSec > 0;
            if (id == kPierce) return aug.pierceCount > 0;
            return aug.additionalProjectiles > 0;
        }

        GemTransactionResult Changed()
        {
            return { false, "선택 조건이 바뀌었습니다. 현재 장비와 빈 소켓을 확인하세요.", {} };
        }
    }

    bool ValidStarterChoices(std::span<const std::string> ids, std::span<const std::uint64_t> keys) noexcept
    {
        if (ids.size() != keys.size() || ids.size() > 2) return false;
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (!keys[i] || (i && (keys[i] <= keys[0] || ids[i] == ids[0]))) return false;
            if (std::ranges::find(kSupports, ids[i]) == kSupports.end() && (i || ids[i] != kSpark)) return false;
        }
        return true;
    }

    bool ValidStarterSequence(const Runtime::PersistentState& state) noexcept
    {
        const auto& keys = state.starterInstances;
        if (keys.empty()) return true;  // 빈 상태 또는 v1 이력
        return ValidStarterChoices(state.starterGrantedIds, keys) &&
            keys.size() <= state.exileLevel && keys.back() < state.nextGemInstanceId;
    }

    unsigned NextStarterChoice(const Runtime::PersistentState& state) noexcept
    {
        if (!ValidStarterSequence(state) || state.starterGrantedIds.size() != state.starterInstances.size())
            return 0;
        const auto count = state.starterInstances.size();
        return count < 2 && count < state.exileLevel ? static_cast<unsigned>(count + 1) : 0;
    }

    std::vector<StarterOption> StarterOptions(const Runtime::PersistentState& state,
        const StarterContext& ctx, std::uint64_t linkInstance)
    {
        std::vector<StarterOption> out;
        if (!ctx.enabled || ctx.pack.Generation() != 1 || ctx.stats.gemGeneration != 1 ||
            !ValidStarterSequence(state) || !state.nextGemInstanceId ||
            state.nextGemInstanceId == std::numeric_limits<std::uint64_t>::max()) return out;
        const unsigned next = NextStarterChoice(state);
        std::string_view wanted;
        if (linkInstance) {
            const auto it = std::ranges::find(state.starterInstances, linkInstance);
            if (it == state.starterInstances.end()) return out;
            wanted = state.starterGrantedIds[it - state.starterInstances.begin()];
        } else if (!next) {
            return out;
        }
        const auto& slots = state.slots;
        const auto empty = std::ranges::find(slots, false, &SkillSlot::occupied);
        auto add = [&](std::string_view id, std::string_view binding, std::size_t index,
            const NativeSpellDescriptor* spell = nullptr) {
            if (index >= slots.size() || (linkInstance ? wanted != id :
                    std::ranges::find(state.starterGrantedIds, id) != state.starterGrantedIds.end())) return;
            const auto slot = static_cast<std::uint8_t>(index);
            auto target = slots[slot];
            const bool fresh = !target.occupied;
            if (fresh) {
                target = { .slotIndex = slot, .occupied = true, .gem = { .gemId = std::string(binding),
                    .socketCount = GemForms::kGen1StarterSockets } };
            }
            const std::string key(id);
            if (!Available(ctx, key) || (id != kSpark && !Applies(target, key, spell, ctx))) return;
            auto revision = std::format("{}:{}:{}:{}:{}:{}:{}:{}:{}", ctx.generation, next, linkInstance,
                id, binding, index, target.gem.instanceId, target.gem.socketCount, ctx.weaponFormId);
            for (const auto& child : target.gem.socketedGems) revision += std::format(":{}", child.instanceId);
            out.push_back({ key, std::string(binding), std::move(revision), slot, fresh });
        };
        const auto firstEmpty = static_cast<std::size_t>(empty - slots.begin());
        const bool bow = ctx.weapon.kind == SkyrimWeaponKind::Bow;
        const bool melee = IsMeleeWeapon(ctx.weapon.kind);
        if ((bow && ctx.bowReady) || (melee && ctx.meleeReady)) {
            const auto binding = bow ? "attack:Bow" : "attack:MeleeSlam";
            const auto resolved = ResolveInput(state.inputAssignments, slots,
                bow ? SkillInputSlot::BowRelease : SkillInputSlot::PowerAttack, ctx.weapon, {}, ctx.pack);
            const auto index = resolved.slotIndex ? *resolved.slotIndex : firstEmpty;
            const auto held = melee ? ResolveInput(state.inputAssignments, slots, SkillInputSlot::PowerAttackHold,
                ctx.weapon, [](const SkillSlot& slot) {
                    return GemForms::AllowsExecution(1, slot.gem.gemId) ? InputReadiness::Ready : InputReadiness::NotReady;
                }, ctx.pack) : ResolvedInput{};
            const bool occupiedInput = held.slotIndex && held.disabledReason == InputDisabledReason::None;
            if (!occupiedInput && (!resolved.slotIndex || resolved.gemId == binding)) {
                add(bow ? kMultishot : kAftershock, binding, index);
                add(bow ? kPierce : kFist, binding, index);
            }
        }
        if (ctx.spellsReady) {
            for (const auto& sp : ctx.spells) {
                if (!sp.hasDamage || !sp.isProjectile || !sp.isRepeatable ||
                    sp.projectileKind != NativeProjectileKind::Missile || sp.baseChargeTime <= 0.0 ||
                    !ParseSpellBindingId(sp.bindingId)) continue;
                const auto found = std::ranges::find_if(slots, [&](const auto& s) {
                    return s.occupied && s.gem.gemId == sp.bindingId;
                });
                const auto index = found == slots.end() ? firstEmpty : static_cast<std::size_t>(found - slots.begin());
                add(kCasting, sp.bindingId, index, &sp);
                add(kMultishot, sp.bindingId, index, &sp);
            }
        }
        const auto spark = std::ranges::find_if(slots, [](const auto& s) {
            return s.occupied && s.gem.gemId == kSpark;
        });
        if (ctx.sparkReady && spark != slots.end()) {
            add(kCasting, kSpark, spark - slots.begin());
            add(kMultishot, kSpark, spark - slots.begin());
        }
        // 지급한 전기불꽃은 장비를 바꾼 뒤에도 빈 칸에 장착할 수 있다.
        if (ctx.sparkReady && spark == slots.end() && out.empty() &&
            (wanted == kSpark || (!linkInstance && next == 1 && !bow && !melee))) {
            add(kSpark, kSpark, firstEmpty);
        }
        return out;
    }

    GemTransactionResult ClaimStarter(Runtime::PersistentState& state, const StarterContext& ctx,
        std::string_view revision, IGemInventoryAdapter& inventory)
    {
        const auto options = StarterOptions(state, ctx);
        const auto it = std::ranges::find(options, revision, &StarterOption::revision);
        if (it == options.end()) return Changed();

        // 실물 전달 전에 두 기록의 메모리를 확보한다. 실패해도 사용한 개체 번호는 재사용하지 않는다.
        auto ids = state.starterGrantedIds;
        auto keys = state.starterInstances;
        ids.push_back(it->id);
        keys.push_back(state.nextGemInstanceId);
        GemInstance gem{ .instanceId = state.nextGemInstanceId++, .gemId = it->id,
            .socketCount = static_cast<std::uint8_t>(it->id == kSpark ? GemForms::kGen1StarterSockets : 0) };
        const auto key = inventory.ReturnGem(std::move(gem));
        if (!key || !key->IsValid()) return { false, "가방에 넣지 못했습니다. 선택 기회는 남아 있습니다.", {} };
        state.starterGrantedIds.swap(ids);
        state.starterInstances.swap(keys);
        return { true, "가방에 받았습니다. 지금 연결하거나 나중에 사용할 수 있습니다.", key };
    }

    GemTransactionResult LinkStarter(Runtime::PersistentState& state, const StarterContext& ctx,
        std::string_view revision, const InventoryItemKey& key, IGemInventoryAdapter& inventory)
    {
        if (!key.IsValid()) return Changed();
        const auto item = inventory.PeekTrackedGem(key);
        if (!item || !item->instanceId || !item->socketedGems.empty()) return Changed();
        const auto options = StarterOptions(state, ctx, item->instanceId);
        const auto it = std::ranges::find(options, revision, &StarterOption::revision);
        if (it == options.end() || it->id != item->gemId) return Changed();

        // 빈 칸 생성과 소켓 장착을 한 번에 반영한다. 실패하면 기존 칸과 수령 기록을 유지한다.
        auto slots = state.slots;
        auto& next = state.nextGemInstanceId;
        const auto slot = it->slot;
        constexpr auto sockets = GemForms::kGen1StarterSockets;
        const bool spell = IsNativeSpellId(it->binding);
        GemTransactionResult result;
        if (it->id == kSpark) {
            result = GemTransaction::EquipSkillGem(slots, next, slot, key, it->id, sockets, ctx.pack, inventory, 1);
        } else {
            if (it->newSlot) {
                const auto bound = spell ?
                    GemTransaction::BindNativeSkill(slots, next, slot, it->binding, sockets, inventory) :
                    GemTransaction::BindNativeAttack(slots, next, slot, it->binding, sockets, inventory, 1);
                if (!bound.ok) return bound;
            }
            std::unordered_set<std::string> types;
            if (spell) {
                const auto desc = std::ranges::find(ctx.spells, it->binding, &NativeSpellDescriptor::bindingId);
                if (desc == ctx.spells.end()) return Changed();
                types = InferNativeSpellSkillTypes(*desc);
            }
            result = GemTransaction::SocketSubGem(slots, next, slot, -1, key, it->id, sockets,
                ctx.pack, inventory, 1, {}, spell ? &types : nullptr);
        }
        if (result.ok) {
            state.slots = std::move(slots);
            if (it->newSlot) state.activeAuraMask &= static_cast<std::uint16_t>(~(1u << slot));
        }
        return result;
    }
}
