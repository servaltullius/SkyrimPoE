#include "test_harness.h"

#include "core/Config.h"
#include "core/DataPack.h"
#include "core/GemForms.h"
#include "core/GemTransaction.h"
#include "core/PowerSkills.h"
#include "core/StatEngine.h"
#include "core/WeaponClass.h"
#include "runtime/AutoTestPopularGems.h"

#include <initializer_list>
#include <memory>
#include <set>
#include <span>
#include <stdexcept>

using namespace SkyrimPoE::Core;
namespace Demo = SkyrimPoE::Runtime::PopularShowcase;

// The suggested combinations share a 100-Spirit character. Test exact fit,
// 1 short, both slot orders, and slot restoration with another skill queued.
namespace
{
    struct ReservedGem
    {
        const char* id;
        const char* held{};
    };

    void CheckPopularReservations(const DataPack& pack)
    {
        auto input = std::make_unique<Layer1Input>();
        auto engine = std::make_unique<StatEngine>();
        input->gemGeneration = 1;
        input->enforceGemReadiness = true;
        input->exileLevel = 90;
        input->passives.poe2 = input->passives.choiceRules = true;
        input->passives.flatDex = input->passives.flatStr = input->passives.flatInt = 180;
        Config cfg;
        cfg.enforceGemRequirements = true;
        cfg.spiritBase = 100;
        std::uint64_t instance = 0;
        auto equip = [&](SkyrimWeaponKind weapon, std::initializer_list<ReservedGem> setup) {
            input->slots = {};
            input->activeAuraMask = 0;
            input->mainHandPoeTypes = PoeWeaponTypes(weapon);
            input->mainWeaponTag = weapon == SkyrimWeaponKind::Bow ? "Bow" :
                weapon == SkyrimWeaponKind::OneHandSword ? "OneHandSword" :
                weapon == SkyrimWeaponKind::OneHandDagger ? "Dagger" : "";
            std::uint8_t slot = 0;
            for (const auto& gem : setup) {
                auto& entry = input->slots[slot];
                entry = { .slotIndex = slot, .occupied = true, .gem = { .instanceId = ++instance, .gemId = gem.id,
                    .level = Demo::kLevel, .socketCount = 2 } };
                if (gem.held) {
                    POE_CHECK(pack.CanTriggerSocketSpell(gem.id, gem.held, 1));
                    entry.gem.socketedGems.push_back({ .instanceId = ++instance, .gemId = gem.held,
                        .level = Demo::kLevel, .socketCount = 2 });
                }
                input->activeAuraMask |= static_cast<std::uint16_t>(1u << slot++);
            }
        };
        auto check = [&](unsigned capacity, unsigned requested, unsigned actual, unsigned active) {
            input->passives.flatSpirit = capacity - 100u;
            engine->SetLayer1(*input);
            (void)engine->RebuildIfDirty(pack, cfg);
            const auto stats = engine->GetSnapshot();
            if (!stats || stats->maxSpirit != capacity || stats->requestedSpirit != requested ||
                stats->reservedSpirit != actual || stats->effectiveActiveAuraMask != active) {
                throw std::runtime_error("reservation " + input->slots[0].gem.gemId + " at " + std::to_string(capacity) +
                    " spirit, requested/reserved/mask: " + (stats ? std::to_string(stats->requestedSpirit) + "/" +
                    std::to_string(stats->reservedSpirit) + "/" + std::to_string(stats->effectiveActiveAuraMask) : "no stats"));
            }
            for (std::size_t i = 0; i < input->slots.size(); ++i) {
                if (!input->slots[i].occupied) continue;
                POE_CHECK(stats->slotStats[i].requirementMet);
                POE_CHECK(stats->slotStats[i].auraActive == ((active & (1u << i)) != 0));
            }
        };

        using W = SkyrimWeaponKind;
        equip(W::OneHandDagger, { { "gem.GrimBargain" }, { "gem.GhostDance" } });
        check(100, 90, 90, 3);
        equip(W::OneHandSword, { { "gem.Berserk" }, { "gem.HeraldOfBlood" }, { "gem.ScavengedPlating" } });
        check(100, 90, 90, 7);
        equip(W::HandToHand, { { "gem.WindDancer" }, { "gem.GhostDance" }, { "gem.Convalescence" } });
        check(100, 90, 60, 6);
        POE_CHECK(engine->GetSnapshot()->weaponBlockedAuraMask == 1);
        input->mainHandPoeTypes = PoeWeaponTypes(W::Bow);
        input->mainWeaponTag = "Bow";
        check(100, 90, 90, 7);
        POE_CHECK(engine->GetSnapshot()->weaponBlockedAuraMask == 0);
        equip(W::HandToHand, { { "gem.Blasphemy", "gem.Despair" }, { "gem.WitheringPresence" } });
        check(100, 90, 90, 3);
        equip(W::Bow, { { "gem.ProjectedMirage", "gem.GasArrow" }, { "gem.WindDancer" } });
        check(100, 90, 90, 3);
        equip(W::HandToHand, { { "gem.SkeletalStormMage" }, { "gem.SkeletalStormMage" } });
        check(100, 80, 80, 3);
        equip(W::OneHandSword, { { "gem.Berserk" }, { "gem.EternalRage" } });
        check(100, 130, 30, 1);
        check(129, 130, 30, 1);
        check(130, 130, 130, 3);
        equip(W::OneHandSword, { { "gem.EternalRage" }, { "gem.Berserk" } });
        check(130, 130, 130, 3);
        check(129, 130, 100, 1);
        check(100, 130, 100, 1);
        equip(W::Bow, { { "gem.Blasphemy", "gem.ElementalWeakness" },
            { "gem.ProjectedMirage", "gem.GasArrow" }, { "gem.WindDancer" } });
        check(150, 150, 150, 7);
        check(149, 150, 120, 3);
        check(100, 150, 60, 1);
        auto& parent = input->slots[0].gem;
        const auto curse = parent.socketedGems.front();
        parent.socketedGems.clear();
        check(100, 90, 90, 6);
        parent.socketedGems.push_back(curse);
        check(100, 150, 60, 1);
        check(150, 150, 150, 7);
    }
}

void CheckDevPopularShowcase(const DataPack& pack)
{
    CheckPopularReservations(pack);
    using A = Demo::Action;
    using W = SkyrimWeaponKind;
    auto l1 = std::make_unique<Layer1Input>();
    l1->gemGeneration = 1;
    l1->exileLevel = 90;
    l1->passives.poe2 = l1->passives.choiceRules = true;
    l1->passives.flatStr = l1->passives.flatInt = l1->passives.flatDex = 180;
    auto engine = std::make_unique<StatEngine>();
    Config cfg;
    cfg.enforceGemRequirements = true;
    cfg.spiritBase = 100;
    std::uint64_t next = 1;
    std::set<std::string_view> shown;
    // 조건부 장면도 같은 구성으로 갖출 수 있어야 한다. 새 젬을 빠짐없이 보이는지는 첫 표로만 센다.
    const auto replay = [&](std::span<const Demo::Step> steps, bool counted) {
        std::uint16_t mask{};
        W weapon = W::HandToHand;
        for (const auto& row : steps) {
            if (row.Start()) {
                mask = 0;
                l1->slots = {};
                weapon = row.action == A::Bow ? W::Bow : row.action == A::Crossbow ? W::Crossbow :
                    row.action == A::SwordPair || row.action == A::Sword ? W::OneHandSword : row.action == A::Dagger ? W::OneHandDagger :
                    row.action == A::Spells ? W::HandToHand : W::OneHandMace;
                l1->mainWeaponTag = row.action == A::Bow ? "Bow" : row.action == A::Crossbow ? "Crossbow" :
                    row.action == A::SwordPair || row.action == A::Sword ? "OneHandSword" : row.action == A::Dagger ? "Dagger" :
                    row.action == A::Spells ? "" : "OneHandMace";
                l1->offWeaponTag = row.action == A::SwordPair ? l1->mainWeaponTag : "";
                l1->equippedGear[1] = {};
                if (row.action == A::Shield)
                    l1->equippedGear[1] = { .occupied = true, .baseArmour = 50 };
                l1->mainHandPoeTypes = PoeWeaponTypes(weapon);
                continue;
            }
            if (row.Crowds()) continue;
            const std::string id(row.gem);
            auto& active = l1->slots.at(row.slot);
            auto check = [&](bool ok, const std::string& description) {
                if (!ok) throw std::runtime_error("showcase " + id + ": " + description);
            };
            if (row.Installs()) {
                const auto* def = pack.FindGem(id, 1);
                check(def && def->GetLevel(Demo::kLevel) && GemForms::AllowsExecution(1, id), "gem or level");
                check(!(mask & (1u << row.slot)), "replaced a reserved skill");
                active = { .slotIndex = row.slot, .occupied = true, .gem = { .instanceId = next++, .gemId = id,
                    .level = Demo::kLevel, .socketCount = 5 } };
                if (!row.held.empty()) {
                    check(pack.CanTriggerSocketSpell(id, std::string(row.held), 1), "held skill");
                    active.gem.socketedGems.push_back({ .instanceId = next++, .gemId = std::string(row.held),
                        .level = Demo::kLevel, .socketCount = 2 });
                }
                for (const auto support : row.supports) {
                    if (support.empty()) continue;
                    const auto fit = GemTransaction::EvaluateSupportForSlot(active, support, pack, 1, true);
                    check(fit.ok, std::string(support) + " " + fit.reason);
                    active.gem.socketedGems.push_back({ .instanceId = next++, .gemId = std::string(support), .level = 1 });
                    shown.insert(support);
                }
                if (row.gem == "gem.Shroud") {
                    for (const auto candidate : { "sup.MagnifiedArea2", "sup.ProlongedDuration2", "sup.CooldownRecovery2" })
                        check(GemTransaction::EvaluateSupportForSlot(active, candidate, pack, 1, true).ok, candidate);
                    for (const auto projectile : { "sup.Pierce1", "sup.Multishot1" })
                        check(!GemTransaction::EvaluateSupportForSlot(active, projectile, pack, 1, true).ok, projectile);
                }
                if (row.action == A::Reserve) mask |= static_cast<std::uint16_t>(1u << row.slot);
                if (row.action == A::Cast) check(def->kind == GemKind::Spell, "hand spell");
                if (row.action == A::Arrow || row.action == A::Bolt)
                    check(row.slot == Demo::kShot && weapon == (row.action == A::Bolt ? W::Crossbow : W::Bow) &&
                        MeetsWeaponRequirement(def->weaponTypes, *l1->mainHandPoeTypes), "projectile weapon");
            }
            check(active.occupied && active.gem.gemId == row.gem, "command must use its loaded gem");
            l1->activeAuraMask = mask;
            engine->SetLayer1(*l1);
            (void)engine->RebuildIfDirty(pack, cfg);
            const auto stats = engine->GetSnapshot();
            check(stats && stats->maxSpirit == 100 && stats->effectiveActiveAuraMask == mask, "reservation");
            const auto& skill = stats->slotStats[row.slot];
            check(skill.gemInstanceId == active.gem.instanceId && skill.requirementMet, "requirements");
            if (row.UsesPower()) check(PowerKindOf(skill.gemId) != PowerKind::None, "power routing");
            if (!row.held.empty()) {
                const auto& child = active.gem.socketedGems.front();
                check(stats->triggeredSpellStats.contains(child.instanceId), "linked spell absent");
                const auto& spell = stats->triggeredSpellStats.at(child.instanceId);
                check(spell.gemId == row.held && spell.requirementMet, "linked spell requirements");
            }
            if (counted && row.action != A::Load) shown.insert(row.gem);
        }
    };
    replay(Demo::kSteps, true);
    replay(Demo::kConditionSteps, false);
    replay(Demo::kWeaponSteps, false);
    unsigned expected{};
    for (const auto& key : GemForms::kDevelopmentKeys) {
        if (key.localFormId < 0x964 || key.localFormId > 0x9A3) continue;
        if (!shown.contains(key.contentId)) throw std::runtime_error("showcase missing " + std::string(key.contentId));
        ++expected;
    }
    POE_CHECK(expected == 64);
}
