#include "PCH.h"

#include "runtime/TotemWorld.h"
#include "runtime/FormIds.h"

#include <map>
#include <set>

namespace SkyrimPoE::Runtime::TotemWorld
{
    namespace
    {
        std::atomic<RE::SpellItem*> power{};
        std::array<std::atomic<RE::TESNPC*>, kBodies.size()> bases{};
        constexpr RE::FormID kAutomatonAbility = 0x90357;
        constexpr RE::FormID kPlayerFaction = 0xDB1;

        struct Retirement
        {
            RE::ActorHandle handle{};
            RE::FormID cell{};
            double disabledSince = -1.0;
            double checkAt{};
        };
        std::map<RE::FormID, Retirement> retiring;
        std::set<RE::FormID> companions;
        std::mutex queueMutex;
        std::atomic<std::uint64_t> worldEpoch{};
        double activeTime{};
        double nextCheck{};

        bool DynamicId(RE::FormID id) noexcept
        {
            // The co-save rejects these sentinel values too.
            return id > 0xFF000000u && id < 0xFFFFFFFFu;
        }

        bool Matches(const RE::TESForm* form, std::string_view editor)
        {
            if (!form || form->IsDeleted()) return false;
            const auto* id = form->GetFormEditorID();
            // Skyrim often discards EditorIDs. The loader also checks type, file and local ID.
            return !id || !*id || editor == id;
        }

        bool Finite(RE::NiPoint3 point)
        {
            return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z);
        }

        RE::TESObjectCELL* PlacementCell(RE::PlayerCharacter* owner, RE::NiPoint3 position)
        {
            auto* cell = owner ? owner->GetParentCell() : nullptr;
            if (!cell || !cell->IsAttached() || !Finite(position)) return nullptr;
            if (cell->IsInteriorCell()) return cell;
            // The aimed point can cross an exterior grid boundary.
            auto* world = owner->GetWorldspace();
            auto* tes = RE::TES::GetSingleton();
            auto* target = tes && world ? tes->GetCell(position) : nullptr;
            return target && target->IsAttached() && target->IsExteriorCell() &&
                target->GetRuntimeData().worldSpace == world ? target : nullptr;
        }
    }

    void BindForms(RE::TESDataHandler* data)
    {
        using namespace FormIds;
        auto* spell = data ? data->LookupForm<RE::SpellItem>(kPower, kPluginName) : nullptr;
        auto* effect = data ? data->LookupForm<RE::EffectSetting>(kProxyPowerEffect, kPluginName) : nullptr;
        power = Matches(spell, kPowerEditor) && effect && !effect->IsDeleted() &&
            spell->GetSpellType() == RE::MagicSystem::SpellType::kLesserPower &&
            spell->GetCastingType() == RE::MagicSystem::CastingType::kFireAndForget &&
            spell->GetDelivery() == RE::MagicSystem::Delivery::kSelf && spell->effects.size() == 1 &&
            spell->effects[0] && spell->effects[0]->baseEffect == effect ? spell : nullptr;

        for (std::size_t i = 0; i < kBodies.size(); ++i) {
            const auto& body = kBodies[i];
            // Enemies must see the turret and pass over a companion. Only the mage wears an outfit.
            const bool companion = i != static_cast<std::size_t>(Shape::Turret);
            auto* npc = data ? data->LookupForm<RE::TESNPC>(body.form, kPluginName) : nullptr;
            bases[i] = Matches(npc, body.editor) && npc->race && npc->race->GetFormID() == body.race &&
                !npc->IsEssential() && !npc->IsProtected() && !npc->IsInvulnerable() && npc->IsGhost() == companion &&
                npc->GetAggressionLevel() == RE::ACTOR_AGGRESSION::kUnaggressive &&
                npc->GetAssistanceLevel() == RE::ACTOR_ASSISTANCE::kHelpsNobody &&
                npc->actorData.speedMult == (companion ? 100 : 0) && npc->actorData.healthOffset == 30000 &&
                !npc->Respawns() && !npc->baseTemplateForm && !npc->deathItem && !npc->numContainerObjects &&
                !npc->perkCount && (companion || !npc->defaultOutfit) && (!npc->actorEffects || !npc->actorEffects->numSpells) &&
                npc->factions.size() == 1 && npc->factions[0].faction &&
                npc->factions[0].faction->GetFormID() == kPlayerFaction && npc->factions[0].rank >= 0 ? npc : nullptr;
        }
    }

    RE::SpellItem* Power() noexcept { return power.load(); }
    RE::TESNPC* Base(Shape shape) noexcept { return bases[static_cast<std::size_t>(shape)].load(); }

    namespace
    {
        bool HasShape(const RE::Actor* actor, Shape shape) noexcept
        {
            const auto* npc = Base(shape);
            return npc && actor && DynamicId(actor->GetFormID()) && actor->GetBaseObject() == npc;
        }
    }

    bool IsCompanion(const RE::Actor* actor) noexcept
    {
        return HasShape(actor, Shape::StormMage) || HasShape(actor, Shape::Wolf);
    }

    bool IsTotem(const RE::Actor* actor) noexcept
    {
        return HasShape(actor, Shape::Turret) || IsCompanion(actor);
    }

    RE::NiPointer<RE::Actor> Rebind(RE::FormID id, Shape shape)
    {
        if (!DynamicId(id) || !Base(shape)) return {};
        auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
        if (!HasShape(actor, shape) || actor->IsDeleted() || actor->GetFormID() != id) return {};
        const auto bound = actor->GetHandle().get();
        if (bound.get() != actor) return {};
        return bound;
    }

    RE::NiPointer<RE::Actor> Spawn(RE::PlayerCharacter* owner, RE::NiPoint3 position, Shape shape)
    {
        auto* npc = Base(shape);
        auto* data = RE::TESDataHandler::GetSingleton();
        auto* cell = PlacementCell(owner, position);
        if (!data || !Power() || !npc || !cell || owner->IsDead() || owner->IsDisabled()) return {};
        const auto handle = data->CreateReferenceAtLocation(npc, position, { 0.0f, 0.0f, owner->GetAngleZ() },
            cell, owner->GetWorldspace(), nullptr, nullptr, RE::ObjectRefHandle{}, false, true);
        const auto ref = handle.get();
        auto* actor = ref ? ref->As<RE::Actor>() : nullptr;
        // An unloaded or engine-deleted actor may have left an unresolved ID. A newly
        // created reference is positive evidence that this ID no longer names that actor.
        if (IsTotem(actor)) {
            const auto id = actor->GetFormID();
            std::scoped_lock lock(queueMutex);
            retiring.erase(id);
            if (shape != Shape::Turret) companions.insert(id);
        }
        if (!Maintain(actor, position)) {
            Retire(actor);
            return {};
        }
        return RE::NiPointer<RE::Actor>(actor);
    }

    bool Maintain(RE::Actor* actor, RE::NiPoint3 position)
    {
        if (!IsTotem(actor) || actor->IsDeleted() || actor->IsDisabled() || actor->IsDead() || !Finite(position))
            return false;
        // Disable may complete later. A queued turret cannot resume firing in that window.
        const auto id = actor->GetFormID();
        {
            std::scoped_lock lock(queueMutex);
            if (retiring.contains(id)) return false;
        }
        auto* owner = RE::PlayerCharacter::GetSingleton();
        auto* cell = actor->GetParentCell();
        if (!owner || !cell || !cell->IsAttached() ||
            (cell->IsInteriorCell() ? cell != owner->GetParentCell() :
                !actor->GetWorldspace() || actor->GetWorldspace() != owner->GetWorldspace())) return false;

        // Keep the actor targetable. Only the runtime fires. The engine can reset teammate on 3D load.
        auto& bits = actor->GetActorRuntimeData().boolBits;
        if (!actor->IsPlayerTeammate()) bits.set(RE::Actor::BOOL_BITS::kPlayerTeammate);
        if (bits.any(RE::Actor::BOOL_BITS::kGivePlayerXP)) bits.reset(RE::Actor::BOOL_BITS::kGivePlayerXP);
        if (!actor->IsActivationBlocked()) actor->SetActivationBlocked(true);
        const auto* state = actor->AsActorState();
        if (state && state->GetLifeState() == RE::ACTOR_LIFE_STATE::kAlive)
            actor->SetLifeState(RE::ACTOR_LIFE_STATE::kRestrained);
        if (actor->Is3DLoaded() && actor->GetPosition().GetDistance(position) > 2.0f)
            actor->SetPosition(position, true);

        // The shared race also applies AbDwarvenAutomatons. Dispel its resistances on this
        // actor alone. Never change a vanilla race or remove AbDwarvenSpiderFX.
        if (auto* target = actor->AsMagicTarget()) {
            target->VisitActiveEffects([](RE::ActiveEffect* effect) {
                if (effect && effect->spell && effect->spell->GetFormID() == kAutomatonAbility &&
                    effect->flags.none(RE::ActiveEffect::Flag::kDispelled)) effect->Dispel(false);
                return RE::BSContainer::ForEachResult::kContinue;
            });
        }
        return true;
    }

    void RetireById(RE::FormID id)
    {
        if (!DynamicId(id)) return;
        std::scoped_lock lock(queueMutex);
        companions.erase(id);
        if (retiring.try_emplace(id).second) nextCheck = activeTime;
    }

    void Retire(RE::Actor* actor)
    {
        if (IsTotem(actor) && !actor->IsDeleted()) RetireById(actor->GetFormID());
    }

    namespace
    {
        // Decision 178: Disable is asynchronous. Never repeat a pending request or
        // SetDelete in the same task. A new handle or cell starts a new observation.
        enum class Action { Wait, Disable, Delete };

        constexpr Action NextAction(bool same, bool disabled, double since, double now)
        {
            if (!disabled) return !same || since >= 0.0 ? Action::Disable : Action::Wait;
            return same && since >= 0.0 && now - since >= 3.0 ? Action::Delete : Action::Wait;
        }
        static_assert(NextAction(false, false, -1, 0) == Action::Disable);
        static_assert(NextAction(true, false, -1, 8) == Action::Wait);
        static_assert(NextAction(true, false, 1, 8) == Action::Disable);
        static_assert(NextAction(false, true, 1, 8) == Action::Wait);
        static_assert(NextAction(true, true, -1, 8) == Action::Wait);
        static_assert(NextAction(true, true, 1, 3.99) == Action::Wait);
        static_assert(NextAction(true, true, 1, 4) == Action::Delete);

        // nullopt means the ID was positively identified as foreign, deleted or retired.
        // An unavailable form, base, attached cell or handle is retried by ID instead.
        std::optional<Retirement> Observe(RE::FormID id, const Retirement& row, double now, std::uint64_t world)
        {
            Retirement next{};
            next.checkAt = now + 1.0;
            auto* form = RE::TESForm::LookupByID(id);
            if (!form) return next;
            const RE::NiPointer<RE::Actor> actor{ form->As<RE::Actor>() };
            if (!actor || actor->IsDeleted() || actor->GetFormID() != id) return std::nullopt;
            if (!actor->GetBaseObject() || !Base()) return next;
            if (!IsTotem(actor.get())) return std::nullopt;
            const auto* cell = actor->GetParentCell();
            if (!cell || !cell->IsAttached()) return next;
            const auto handle = actor->GetHandle();
            if (handle.get().get() != actor.get()) return next;

            next.handle = handle;
            next.cell = cell->GetFormID();
            const bool same = row.handle == handle && row.cell == next.cell;
            const bool disabled = actor->IsDisabled();
            if (disabled) next.disabledSince = same && row.disabledSince >= 0.0 ? row.disabledSince : now;
            if (world != worldEpoch.load()) return next;
            switch (NextAction(same, disabled, row.disabledSince, now)) {
            case Action::Disable:
                actor->Disable();
                break;
            case Action::Delete:
                actor->SetDelete(true);
                return std::nullopt;
            case Action::Wait:
                break;
            }
            return next;
        }
    }

    void Tick(double seconds)
    {
        // All engine calls stay outside the save-side lock. Reset invalidates the whole
        // snapshot, including any queued ID for which there is not yet a handle.
        std::vector<std::pair<RE::FormID, Retirement>> work;
        std::uint64_t world{};
        double now{};
        {
            std::scoped_lock lock(queueMutex);
            if (retiring.empty()) return;
            if (std::isfinite(seconds) && seconds > 0.0) activeTime += seconds;
            if (activeTime < nextCheck) return;
            world = worldEpoch.load();
            now = activeTime;
            nextCheck = now + 1.0;
            for (const auto& [id, row] : retiring) {
                if (now >= row.checkAt) work.emplace_back(id, row);
                else nextCheck = std::min(nextCheck, row.checkAt);
            }
        }
        for (const auto& [id, row] : work) {
            if (world != worldEpoch.load()) return;
            const auto next = Observe(id, row, now, world);
            std::scoped_lock lock(queueMutex);
            if (world != worldEpoch.load()) return;
            const auto it = retiring.find(id);
            if (it == retiring.end()) continue;
            if (next) it->second = *next;
            else retiring.erase(it);
        }
    }

    std::size_t PendingCount()
    {
        std::scoped_lock lock(queueMutex);
        return retiring.size() + companions.size();
    }

    std::vector<RE::FormID> Pending()
    {
        std::scoped_lock lock(queueMutex);
        std::vector<RE::FormID> result(companions.begin(), companions.end());
        result.reserve(result.size() + retiring.size());
        for (const auto& entry : retiring) result.push_back(entry.first);
        return result;
    }

    void RestorePending(RE::FormID id)
    {
        RetireById(id);
    }

    void Reset()
    {
        std::scoped_lock lock(queueMutex);
        ++worldEpoch;
        activeTime = nextCheck = 0.0;
        retiring.clear();
        companions.clear();
    }
}
