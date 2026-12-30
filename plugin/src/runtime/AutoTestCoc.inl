// 치명타 시 시전 측정(-Only showcase -Scenes coc). 레벨마다 갖춘 회오리바람 빌드를 실제로 입고 배워, 치명타를 고정하지 않고 돌면서
// 에너지가 얼마나 쌓이고 몇 번 발동하는지 잰다. 에너지 식(결정 304)을 바꾸면 이 장면으로 다시 잰다. 저장하지 않는다.
struct CocGear
{
    Core::EquipSlot slot;
    std::string_view base;
    std::vector<double> implicits;
    std::vector<Core::Gen1RolledAffix> affixes;
};

struct CocBuild
{
    std::uint32_t level = 1;
    std::string_view classId;
    std::uint32_t milestones = 0;
    std::uint8_t cycloneLevel = 1, metaLevel = 1, sockets = 2;
    std::vector<std::string_view> supports;
    double hit = 0.0, critPct = 0.0;  // 게임 밖에서 계산한 회전 한 대의 PoE 피해와 치명타 확률. 게임에서 다르면 빌드가 덜 갖춰진 것이다
    std::vector<CocGear> gear;
    std::vector<std::uint32_t> nodes;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> attributes;
};

#include "AutoTestCocBuilds.inl"

constexpr std::string_view kCocGem = "gem.CastOnCriticalStrike";
constexpr float kCocFoeLife = 1000.0f;  // 잡는 데 드는 에너지를 견줄 적의 생명

CycloneTelemetry CocSpun()
{
    auto now = CycloneRuntime::GetTelemetry();
    const auto& from = g_showcase.coc.spin;
    now.areaHitTicks -= from.areaHitTicks;
    now.dealDamageHits -= from.dealDamageHits;
    now.critHits -= from.critHits;
    now.healthDealt -= from.healthDealt;
    return now;
}

void StartCocCount(const std::string& name, std::size_t foes)
{
    constexpr double kFullEnergy = 150.0;  // 화염구와 얼음 송곳의 시전 시간 합 1.5초 × 100
    const auto view = MetaRuntime::GetSlotViews()[kPowerSlot];
    const auto stood = std::ranges::count_if(g_melee.targets, [](const auto& handle) {
        const auto actor = handle.get();
        return actor && !actor->IsDead();
    });
    if (static_cast<std::size_t>(stood) != foes) ShowcaseFailed(std::format("{}: 적 {}명 가운데 {}명만 서 있음", name, foes, stood));
    const auto ready = std::ranges::count_if(view.children, &MetaRuntime::ChildView::valid);
    if (ready != 2 || std::abs(view.maxEnergy - kFullEnergy) > 0.01)
        ShowcaseFailed(std::format("{}: 쓸 수 있는 담긴 주문 {}개, 최대 에너지 {:.1f}", name, ready, view.maxEnergy));
    g_showcase.coc = { Clock::now(), CycloneRuntime::GetTelemetry(), view.energy, view.triggers, view.skippedForMagicka, view.energy };
}

// 도는 동안 틱마다 부른다. 에너지가 오른 몫을 적고, 그때의 능력치로 치명타 한 번의 몫을 계산해 둔다.
void WatchCocEnergy(const CocBuild& build, bool boss)
{
    auto& mark = g_showcase.coc;
    const auto energy = MetaRuntime::GetSlotViews()[kPowerSlot].energy;
    if (energy > mark.seen) mark.gains.push_back(energy - mark.seen);
    mark.seen = energy;
    const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
    const auto values = g_dataPack ? Core::ReadMetaGemValues(*g_dataPack, std::string(kCocGem), build.metaLevel) : std::nullopt;
    if (!stats || !values) return;
    const auto& spin = stats->slotStats[kSpinSlot];
    mark.hit = spin.baseHitDamage.TotalAverage();
    mark.critPct = spin.EffectiveCritChancePct();
    mark.mult = std::max(1.0, spin.critMultiplierPct / 100.0);
    mark.perCrit = Core::ComputeMetaEnergyGain(*values, Core::MetaEnergyTrigger::CriticalHit, boss,
        mark.hit * mark.mult, Core::MapSystem::AilmentThreshold(build.level), UserSettingsStore::Get()->critEnergyNormalMult) *
        (1.0 + stats->passiveAilments.metaEnergyGainIncPct / 100.0);
}

// 회전이 멎은 뒤 부른다. 쌓인 에너지는 발동에 쓴 몫까지 더한다. 발동 때 넘쳐서 버린 몫은 빠진다.
void LogCocCount(const std::string& name, std::uint32_t level, bool boss, double seconds, bool endless)
{
    const auto spun = CocSpun();
    const auto view = MetaRuntime::GetSlotViews()[kPowerSlot];
    const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
    if (!stats || !view.isMeta || !view.active || view.maxEnergy <= 0.0) return ShowcaseFailed(std::format("{}: 치명타 시 시전이 꺼져 있음", name));
    const auto fired = view.triggers - g_showcase.coc.triggers;
    const double gained = fired * view.maxEnergy + view.energy - g_showcase.coc.energy;
    const auto kills = std::ranges::count_if(g_melee.targets, [](const auto& handle) {
        const auto actor = handle.get();
        return actor && actor->IsDead();
    });
    LogInfo(std::format("coc 결과 | {} | Lv {} | {:.1f}초 | 회전 {} | 적중 {} | 치명타 {} | 시작 {:.1f} | 에너지 {:.3f}/{:.0f} | 치명타당 {:.3f}(계산 {:.3f}) | 발동 {} | 매지카 부족 {} | 줄인 생명 {:.0f} | 처치 {}/{} | 보스 {}",
        name, level, seconds, spun.areaHitTicks, spun.dealDamageHits, spun.critHits, g_showcase.coc.energy, gained, view.maxEnergy,
        spun.critHits ? gained / spun.critHits : 0.0, g_showcase.coc.perCrit, fired, view.skippedForMagicka - g_showcase.coc.skipped,
        spun.healthDealt, kills, g_melee.targets.size(), boss));
    std::string gains;
    for (const double gain : g_showcase.coc.gains) gains += std::format(" {:.2f}", gain);
    LogInfo(std::format("coc 적립 | 도는 동안 한 대 {:.0f}, 치명타 {:.1f}%, 배율 {:.2f} |{}", g_showcase.coc.hit, g_showcase.coc.critPct, g_showcase.coc.mult, gains));
    // 죽지 않는 적은 도는 내내 모두 맞아야 한다. 덜 맞았으면 적이 반경 밖에 있다.
    if (const auto due = spun.areaHitTicks * g_melee.targets.size(); endless && spun.dealDamageHits * 10 < due * 9)
        ShowcaseFailed(std::format("{}: 회전 {}번에 적 {}명이 {}대만 맞음", name, spun.areaHitTicks, g_melee.targets.size(), spun.dealDamageHits));
    if (stats->exileLevel != level) ShowcaseFailed(std::format("{}: 도중에 레벨이 {}로 바뀜", name, stats->exileLevel));
    if (!endless) {
        const auto from = RE::PlayerCharacter::GetSingleton()->GetPosition();
        for (const auto& handle : g_melee.targets) {
            const auto foe = handle.get();
            if (foe && !foe->IsDead())
                ShowcaseFailed(std::format("{}: 적이 남음. 생명 {:.0f}, 몸까지 {:.0f}", name,
                    foe->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth), ProjectileGeometry::DistanceToBody(from, foe.get())));
        }
        return;  // 몇 대 만에 죽는 적에게는 치명타가 한 번도 나지 않을 수 있다.
    }
    if (std::exchange(g_showcase.keepMagicka, false)) return;  // 매지카가 떨어지면 몇 번 돌지 못한다.
    if (spun.critHits == 0) return ShowcaseFailed(std::format("{}: 치명타가 나지 않음", name));
    if (!(gained > 0.0)) return ShowcaseFailed(std::format("{}: 치명타 {}번에 에너지가 쌓이지 않음", name, spun.critHits));
    // 발동할 때 넘친 에너지는 버려서 계산보다 조금 적다. 보스는 한 번에 많이 차서 더 많이 버리므로 재지 않는다.
    if (const double ratio = gained / spun.critHits / g_showcase.coc.perCrit; !boss && !(ratio > 0.85 && ratio < 1.05))
        ShowcaseFailed(std::format("{}: 치명타 한 번의 에너지가 계산의 {:.2f}배", name, ratio));
}

void WearCocBuild(RE::PlayerCharacter* p, const CocBuild& build)
{
    using Slot = Core::EquipSlot;
    static const std::map<Slot, std::span<const RE::FormID>> kForms{
        { Slot::MainHand, std::span(&kIronSwordId, 1) }, { Slot::Helmet, kShowcaseHelmets }, { Slot::Body, kItemsHeavyCuirassIds },
        { Slot::Gloves, kShowcaseGloves }, { Slot::Boots, kShowcaseBoots }, { Slot::Amulet, kShowcaseNecklaces },
        { Slot::Ring1, kShowcaseRings }, { Slot::Ring2, kShowcaseRings } };
    for (const auto slot : { Slot::Ring2, Slot::Ring1, Slot::Amulet, Slot::Boots, Slot::Gloves, Slot::Body, Slot::Helmet, Slot::MainHand }) TakeOffShowcaseGear(p, slot);
    bool chosen = false;
    SaveLoad::UpdateState([&](PersistentState& st) {
        st.exileLevel = build.level;
        st.tree = {};
        st.tree.ascendancyMilestonesBitmask = build.milestones;
        const auto* cls = g_treeData ? g_treeData->FindClassByContentId(std::string(build.classId)) : nullptr;
        chosen = cls && Core::PassiveTree::SelectClass(*g_treeData, st.tree, std::string(build.classId)).ok;
        st.tree.allocatedNodes = build.nodes;
        st.tree.attributeSelections = { build.attributes.begin(), build.attributes.end() };
    });
    if (!chosen) return ShowcaseFailed(std::format("coc Lv {}: 직업 {}을 고르지 못함", build.level, build.classId));
    // 능력치를 채우는 장신구부터 입는다.
    for (auto item = build.gear.rbegin(); item != build.gear.rend(); ++item) {
        (void)WearShowcaseRecord(p, item->slot, kForms.at(item->slot), { .baseId = std::string(item->base), .rarity = Core::Gen1Rarity::Rare,
            .itemLevel = build.level, .implicitValues = item->implicits, .affixes = item->affixes });
    }
    FillGemSlot(kSpinSlot, { "gem.Cyclone", build.supports, build.cycloneLevel, build.sockets });
    static constexpr std::array<std::uint32_t, 2> kChildren{ kVanillaFireball, kVanillaIceSpike };
    FillMetaSlot(p, { kCocGem, {}, build.metaLevel, build.sockets }, kChildren);
    (void)RefreshShowcaseStats();
}

// 입은 것이 모두 켜졌고 게임 밖에서 계산한 수치와 같은지 본다.
void CheckCocBuild(const CocBuild& build)
{
    const auto stats = RefreshShowcaseStats();
    if (!stats) return ShowcaseFailed("coc: 능력치가 없음");
    const auto& spin = stats->slotStats[kSpinSlot];
    const double hit = spin.baseHitDamage.TotalAverage(), crit = spin.EffectiveCritChancePct();
    LogInfo(std::format("coc 빌드 | Lv {} | 한 대 {:.0f}(계산 {:.0f}) | 치명타 {:.1f}%(계산 {:.1f}%) | 배율 {:.0f}% | 공속 ×{:.2f} | 범위 ×{:.2f} | 패시브 에너지 +{:.0f}% | 힘 {} 민첩 {} 지능 {} | 정신력 {} | 노드 {} | 기준값 {:.0f} | 일반 적 에너지 ×{:.1f}",
        build.level, hit, build.hit, crit, build.critPct, spin.critMultiplierPct, spin.attackSpeedMult, spin.areaMult, stats->passiveAilments.metaEnergyGainIncPct,
        stats->str, stats->dex, stats->intel, stats->maxSpirit, build.nodes.size(), Core::MapSystem::AilmentThreshold(build.level),
        UserSettingsStore::Get()->critEnergyNormalMult));
    for (const auto& item : build.gear)
        if (!stats->gearSlotActive[static_cast<std::size_t>(item.slot)]) ShowcaseFailed(std::format("coc Lv {}: {}의 요구 능력치가 모자람", build.level, item.base));
    if (!spin.requirementMet || !stats->slotStats[kPowerSlot].requirementMet) ShowcaseFailed(std::format("coc Lv {}: 젬의 요구 능력치가 모자람", build.level));
    if ((stats->effectiveActiveAuraMask & kPowerMask) == 0) ShowcaseFailed(std::format("coc Lv {}: 치명타 시 시전이 켜지지 않음", build.level));
    if (std::abs(hit / build.hit - 1.0) > 0.02 || std::abs(crit - build.critPct) > 0.5) ShowcaseFailed(std::format("coc Lv {}: 계산한 빌드와 수치가 다름", build.level));
}

std::vector<MeleeProbeAction> BuildCocActions()
{
    using K = MeleeProbeAction::Kind;
    static constexpr std::array kAround{ std::pair{ 70.0f, 0.0f }, std::pair{ -70.0f, 0.0f }, std::pair{ 0.0f, -70.0f }, std::pair{ 0.0f, 70.0f } };
    static constexpr std::array kAhead{ std::pair{ 70.0f, 0.0f } };
    constexpr float kEndless = 1.0e6f;  // 재는 동안 죽지 않는 생명
    constexpr int kWaves = 8;
    ShowcaseScript script;
    // 맞아 밀려난 적과 적에게 밀린 플레이어를 제자리에 붙든다. 범위를 줄이는 보조를 끼워 조금만 밀려도 적이 회전 밖으로 나간다.
    const auto hold = [](RE::PlayerCharacter* p) {
        if (p->GetPosition().GetDistance(g_showcase.home) > 15.0f) p->SetPosition(g_showcase.home, true);
        for (std::size_t i = 0; i < g_melee.targets.size() && i < g_showcase.crowdAt.size(); ++i) {
            const auto actor = g_melee.targets[i].get();
            if (actor && !actor->IsDead() && actor->GetPosition().GetDistance(g_showcase.crowdAt[i]) > 25.0f) actor->SetPosition(g_showcase.crowdAt[i], true);
        }
    };
    const auto measure = [&](const std::string& name, const CocBuild& build, bool boss, float seconds, std::function<bool()> until = {}, bool keepMagicka = false) {
        const auto level = build.level;
        const bool endless = !until;
        script.Title(name);
        script.Wait(0.6f);
        script.Custom([=](RE::PlayerCharacter* p) {
            StartCocCount(name, boss ? kAhead.size() : kAround.size());
            g_showcase.keepMagicka = keepMagicka;
            if (keepMagicka) LogInfo(std::format("coc 매지카 | {} | 최대 {:.0f}, 채워 주지 않음", name, p->AsActorValueOwner()->GetPermanentActorValue(RE::ActorValue::kMagicka)));
        });
        script.list.push_back({ .kind = K::Hold, .value = seconds, .right = true, .run = [&build, hold, boss](RE::PlayerCharacter* p) { hold(p); WatchCocEnergy(build, boss); }, .until = std::move(until) });
        script.Custom([](RE::PlayerCharacter*) { g_showcase.sceneStart = Clock::now(); });
        script.Wait(1.6f);
        script.Custom([=](RE::PlayerCharacter*) {
            LogCocCount(name, level, boss, std::chrono::duration<double>(g_showcase.sceneStart - g_showcase.coc.at).count(), endless);
        });
    };
    script.View(false);  // 1인칭에서는 적을 세우는 자리가 옆으로 160 밀린다(ShowcaseSpot)
    for (const auto& build : CocBuilds()) {
        const auto level = build.level;
        ClearShowcaseCrowd(script);
        script.Custom([&build](RE::PlayerCharacter* p) { WearCocBuild(p, build); });
        script.Wait(2.0f);
        script.Draw();
        script.Custom([&build](RE::PlayerCharacter*) { CheckCocBuild(build); });

        StandShowcaseCrowd(script, kAround, kEndless, 0.0f);
        measure(std::format("치명타 시 시전 Lv {}: 일반 적 넷", level), build, false, 30.0f);
        measure(std::format("치명타 시 시전 Lv {}: 일반 적 넷, 매지카를 채우지 않음", level), build, false, 40.0f, {}, true);

        StandShowcaseCrowd(script, kAhead, kEndless, 0.0f);
        script.Custom([](RE::PlayerCharacter*) {
            constexpr RE::FormID kBossRefType = 0x000130F7;  // LocTypeBoss
            const auto foe = g_melee.targets.empty() ? RE::NiPointer<RE::Actor>{} : g_melee.targets.front().get();
            auto* type = RE::TESForm::LookupByID<RE::BGSLocationRefType>(kBossRefType);
            auto* mark = foe && type ? RE::BSExtraData::Create<RE::ExtraLocationRefType>() : nullptr;
            if (!mark) return ShowcaseFailed("coc: 보스 표시를 달지 못함");
            mark->locRefType = type;
            foe->extraList.Add(mark);
            if (!SkillExecution::IsBossOrDragon(foe.get())) ShowcaseFailed("coc: 보스로 보지 않음");
        });
        measure(std::format("치명타 시 시전 Lv {}: 보스 하나", level), build, true, 40.0f);
        measure(std::format("치명타 시 시전 Lv {}: 보스 하나, 매지카를 채우지 않음", level), build, true, 40.0f, {}, true);

        for (int wave = 1; wave <= kWaves; ++wave) {
            StandShowcaseCrowd(script, kAround, 0.0f, 0.0f);
            script.Custom([level](RE::PlayerCharacter*) {
                // 앞 무리의 경험치로 레벨이 오르면 기준값과 빌드가 달라진다.
                SaveLoad::UpdateState([&](PersistentState& st) { st.exileLevel = level; st.exileXp = 0; });
                (void)RefreshShowcaseStats();
                for (const auto& handle : g_melee.targets) {
                    const auto actor = handle.get();
                    if (!actor) continue;
                    auto* values = actor->AsActorValueOwner();
                    values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kPermanent, RE::ActorValue::kHealth, kCocFoeLife - values->GetPermanentActorValue(RE::ActorValue::kHealth));
                }
            });
            measure(std::format("치명타 시 시전 Lv {}: 생명 {:.0f}인 적 넷 잡기 {}/{}", level, kCocFoeLife, wave, kWaves), build, false, 10.0f, [] {
                return std::ranges::all_of(g_melee.targets, [](const auto& handle) {
                    const auto actor = handle.get();
                    return !actor || actor->IsDead();
                });
            });
        }
    }
    ClearShowcaseCrowd(script);
    return std::move(script.list);
}
