#include "PCH.h"
#include "runtime/SkillBuffRuntime.h"

#include "core/BuffShow.h"
#include "core/DamageConversion.h"
#include "core/DataPack.h"
#include "core/PassiveConditions.h"
#include "core/StatEngine.h"
#include "runtime/CameraShake.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/TotemRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"
#include "runtime/SwordSkillRuntime.h"

namespace SkyrimPoE::Runtime::SkillBuffRuntime
{
    namespace
    {
        constexpr double kDetectionInterval = 0.25;

        struct Location
        {
            RE::FormID id = 0;
            bool exterior = false;
            bool operator==(const Location&) const = default;
        };

        Location Place(const RE::Actor* actor)
        {
            const auto* cell = actor ? actor->GetParentCell() : nullptr;
            if (!cell) return {};
            if (!cell->IsExteriorCell()) return { cell->GetFormID(), false };
            const auto* world = actor->GetWorldspace();
            return world ? Location{ world->GetFormID(), true } : Location{};
        }

        struct Banner
        {
            std::uint64_t gem = 0;
            Core::BannerBuff buff;
            RE::NiPoint3 at;
            Location place;
            double radius = 0.0;
            double remaining = 0.0;
            float yaw = 0.0f;
            double cost = 0.0;
            double linger = 0.0;
            double elapsed = 0.0;

            [[nodiscard]] bool Covers(const RE::Actor* actor) const
            {
                return remaining > 0.0 && Place(actor) == place && actor->GetPosition().GetDistance(at) <= radius;
            }
        };

        // 꿰인 소환수는 제자리에 묶인다. 죽거나 사라지면 버프가 곧바로 끝난다.
        struct Offering
        {
            std::uint64_t gem = 0;
            double spellDamageIncPct = 0.0;
            double remaining = 0.0;
            RE::ActorHandle minion;
            RE::NiPoint3 at;
            float size = 1.0f;
            double elapsed = 0.0;
        };

        // 소모된 징표가 떠 있던 적과, 표식이 내려와 터질 가슴
        struct SpentMark
        {
            RE::FormID actor = 0;
            RE::NiPoint3 at;
            float scale = 1.0f;
        };

        struct State
        {
            Core::Tailwind tailwind;
            Core::StealthEntry stealth;
            Core::BowMarks marks;
            Banner banner;
            Offering offering;
            bool hidden = false;
            double untilDetection = 0.0;
            double recentMark = 0.0;
            bool insideBanner = false;
            std::vector<SpentMark> spentMarks;  // 다음 갱신에 그린다
        };

        // 깃발의 영광은 공격이 맞을 때마다 센다. 젬 값은 스냅숏이 바뀔 때만 다시 읽는다.
        struct BannerGlory
        {
            std::uint64_t gem = 0;
            double perPower = 0.0;
            double uniqueMult = 1.0;
        };

        std::mutex g_mutex;
        State g_state;
        BannerGlory g_bannerGlory;
        std::uint64_t g_gloryVersion = 0;
        Core::StatEngine* g_engine = nullptr;
        const Core::DataPack* g_pack = nullptr;

        [[nodiscard]] bool Blocked()
        {
            const auto run = MapDeviceRuntime::GetActiveRunId();
            return MapDeviceRuntime::IsUninstallCleanupActive() || MapDeviceRuntime::IsDeathEscapeInFlight() ||
                (run && !MapDeviceRuntime::IsRunRewardable(run));
        }

        [[nodiscard]] Core::MonsterRarity RarityOf(const RE::Actor* actor)
        {
            const auto profile = MonsterRuntime::GetProfileCopy(actor->GetFormID());
            return profile ? profile->rarity : Core::MonsterRarity::Normal;
        }

        struct SlottedGem
        {
            std::uint64_t instance = 0;
            std::uint8_t level = 1;
            std::uint8_t quality = 0;
        };

        [[nodiscard]] std::optional<SlottedGem> GemIn(std::uint8_t slot, const Core::StatSnapshot& stats)
        {
            const auto state = SaveLoad::GetStateCopy();
            if (slot >= state.slots.size() || !state.slots[slot].occupied) return std::nullopt;
            const auto& gem = state.slots[slot].gem;
            if (gem.instanceId != stats.slotStats[slot].gemInstanceId) return std::nullopt;
            return SlottedGem{ gem.instanceId, gem.level, stats.SkillQuality(gem.quality) };
        }

        // 웅크리거나 투명해진 채로 어떤 적도 알아채지 못한 상태.
        [[nodiscard]] bool IsHidden(RE::PlayerCharacter* player)
        {
            const auto* values = player->AsActorValueOwner();
            if (!player->IsSneaking() && !(values && values->GetActorValue(RE::ActorValue::kInvisibility) > 0.0f)) return false;
            const auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return false;
            for (const auto& handle : lists->highActorHandles) {
                const auto actor = handle.get();
                if (actor && actor.get() != player && !actor->IsDead() && actor->Is3DLoaded() &&
                    actor->IsHostileToActor(player) && actor->RequestDetectionLevel(player) > 0) return false;
            }
            return true;
        }

        void RefreshBannerGlory(const Core::StatSnapshot& stats)
        {
            if (stats.version == g_gloryVersion) return;
            g_gloryVersion = stats.version;
            BannerGlory found;
            for (std::size_t i = 0; i < stats.slotStats.size(); ++i) {
                const auto& slot = stats.slotStats[i];
                if (!slot.auraActive || Core::PowerKindOf(slot.gemId) != Core::PowerKind::Banner) continue;
                const auto gem = GemIn(static_cast<std::uint8_t>(i), stats);
                const auto skill = gem && g_pack ? Core::ReadBannerSkill(*g_pack, gem->level, stats.requiredAttributeSkillLevels, gem->quality) : std::nullopt;
                if (skill) found = { gem->instance, skill->gloryPerPower, skill->uniqueGloryMult };
                break;
            }
            std::scoped_lock lock(g_mutex);
            g_bannerGlory = found;
        }

        // 넓은 천이 적과 조준점을 가리지 않게 카메라가 선 쪽의 반대편 옆에 꽂는다. 그쪽이 벽이나 낭떠러지면 다른 쪽, 둘 다 막혔으면 발밑이다.
        [[nodiscard]] RE::NiPoint3 BannerSpot(RE::PlayerCharacter* player)
        {
            constexpr float kAside = 95.0f, kAhead = 120.0f, kHalfCloth = 42.0f, kNearest = 60.0f, kWaist = 60.0f, kStep = 40.0f;
            const auto feet = player->GetPosition();
            const float facing = player->GetAngleZ();
            const RE::NiPoint3 forward{ std::sin(facing), std::cos(facing), 0.0f };
            const RE::NiPoint3 right{ forward.y, -forward.x, 0.0f };
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto view = camera && camera->cameraRoot ? camera->cameraRoot->world.translate - feet : RE::NiPoint3{};
            const float first = view.x * right.x + view.y * right.y >= 0.0f ? -1.0f : 1.0f;
            for (const float side : { first, -first }) {
                auto away = forward * kAhead + right * (side * kAside);
                const float reach = away.Length();
                away = away / reach;
                const float open = ProjectileRuntime::WallDistance(player, feet + RE::NiPoint3{ 0.0f, 0.0f, kWaist }, away, reach + kHalfCloth) - kHalfCloth;
                if (open < kNearest) continue;
                auto at = feet + away * open;
                at.z = ProjectileRuntime::GroundZ(player, at);
                if (std::isfinite(at.z) && std::abs(at.z - feet.z) <= kStep) return at;
            }
            const float under = ProjectileRuntime::GroundZ(player, feet);
            return { feet.x, feet.y, std::isfinite(under) ? under : feet.z };
        }

        [[nodiscard]] std::string PlantBanner(std::uint8_t slot, const Core::StatSnapshot& stats, RE::PlayerCharacter* player)
        {
            const auto gem = GemIn(slot, stats);
            const auto skill = gem ? Core::ReadBannerSkill(*g_pack, gem->level, stats.requiredAttributeSkillLevels, gem->quality) : std::nullopt;
            if (!skill) return "SkyrimPoE: 깃발의 값을 읽지 못했습니다.";
            const auto generation = CombatHooks::CombatGeneration();
            if (!PassiveRuntime::SpendGlory(stats, gem->instance, generation)) return "SkyrimPoE: 깃발의 영광이 부족합니다.";
            const auto at = BannerSpot(player);
            const double radius = skill->radiusPoe * Core::kPoe2ToSkyrimDistanceScale * stats.slotStats[slot].areaMult;
            const auto& a = stats.passiveAilments.allies;
            std::uint64_t replaced{};
            {
                std::scoped_lock lock(g_mutex);
                replaced = g_state.banner.gem;
                g_state.banner = { gem->instance, skill->buff, at, Place(player), radius,
                    skill->durationSec * (stats.skillDurationMultiplier + a.bannerDurationIncPct / 100.0) *
                        stats.slotStats[slot].supportDamage.durationMult,
                    -player->GetAngleZ(), stats.slotStats[slot].gloryCost };
            }
            if (replaced && replaced != gem->instance) PassiveRuntime::SetBannerPlanted(stats, replaced, false);
            PassiveRuntime::SetBannerPlanted(stats, gem->instance, true);
            PassiveRuntime::QueueInstantRecovery(stats.poeMaxLife * a.bannerLifePct / 100.0,
                stats.bloodMagic ? 0.0 : stats.poeMaxMana * a.bannerManaPct / 100.0, generation);
            if (a.bannerCleanse) AilmentRuntime::ClearPlayerDamagingAilments(false);
            ModelEffects::Play(ModelEffects::kBannerPlant, at, static_cast<float>(radius) / ModelEffects::kModelRadius, Core::kBannerPlantSec);
            SoundEffects::Play(SoundEffects::SoundCue::BannerPlant, at);
            return {};
        }

        struct Sigil
        {
            RE::NiPoint3 at;
            float scale = 1.0f;
        };

        // 징표는 머리 위에 뜬다. 바로 위에는 다른 모드의 이름과 체력 막대가 놓이므로 그보다 높이 둔다. 큰 적일수록 멀리서 보므로 크게 그린다.
        [[nodiscard]] Sigil SigilOver(RE::Actor* target)
        {
            const float height = std::max(60.0f, target->GetHeight());
            return { target->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, height + 46.0f }, std::clamp(height / 128.0f, 0.8f, 2.2f) };
        }

        [[nodiscard]] std::string ApplyMark(std::uint8_t slot, const Core::StatSnapshot& stats,
            const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
        {
            const auto gem = GemIn(slot, stats);
            if (!gem) return "SkyrimPoE: 징표의 값을 읽지 못했습니다.";
            const auto& slotStats = stats.slotStats[slot];
            const auto kind = Core::PowerKindOf(slotStats.gemId);
            const auto& a = stats.passiveAilments.allies;
            const auto duration = stats.skillDurationMultiplier * slotStats.supportDamage.durationMult;
            const auto markDuration = duration + a.markDurationIncPct / 100.0 * slotStats.supportDamage.durationMult;
            std::optional<Core::FreezingMarkSkill> freezing;
            Core::MarkSkill skill;
            if (kind == Core::PowerKind::FreezingMark) {
                freezing = Core::ReadFreezingMarkSkill(*g_pack, gem->level, stats.requiredAttributeSkillLevels, gem->quality);
                if (!freezing) return "SkyrimPoE: 동결의 징표 값을 읽지 못했습니다.";
                skill.durationSec = freezing->durationSec;
                freezing->buffDurationSec *= duration;
            } else {
                const auto sniper = Core::ReadMarkSkill(*g_pack, gem->level, stats.requiredAttributeSkillLevels, gem->quality);
                if (!sniper || kind != Core::PowerKind::Mark) return "SkyrimPoE: 징표의 값을 읽지 못했습니다.";
                skill = *sniper;
            }
            const auto target = ProjectileRuntime::FindAimed(ProjectileRuntime::AimedAt::Enemy, aimOrigin, aimDir);
            if (!target) return "SkyrimPoE: 징표를 걸 적이 조준선에 없습니다.";
            const auto limit = 1u + static_cast<unsigned>(std::clamp(stats.passiveAilments.additionalMarks, 0.0, 10.0));
            {
                std::scoped_lock lock(g_mutex);
                if (!g_state.marks.Apply(target->GetFormID(), skill.durationSec * markDuration,
                        skill.critBonusPct, limit, freezing)) return "SkyrimPoE: 징표를 걸 수 없습니다.";
                if (a.markMovementPct) g_state.recentMark = Core::kRecentlySeconds;
            }
            SoundEffects::Play(SoundEffects::SoundCue::MarkCast, ProjectileGeometry::ActorAimCenter(target.get()));
            return {};
        }

        // 서 있던 말뚝을 치우고, 그 자세에서 부서지는 모델로 바꾼다.
        void ShatterOffering(const Offering& offering)
        {
            ModelEffects::Drop(ModelEffects::Owner::Offering, 0);
            ModelEffects::Drop(ModelEffects::Owner::Offering, 1);
            ModelEffects::Play(ModelEffects::kOfferingBreak, offering.at, offering.size, Core::kOfferingBreakSec);
            SoundEffects::Play(SoundEffects::SoundCue::OfferingBreak, offering.at);
        }

        [[nodiscard]] std::string RaiseOffering(std::uint8_t slot, const Core::StatSnapshot& stats,
            const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
        {
            const auto gem = GemIn(slot, stats);
            const auto skill = gem ? Core::ReadOfferingSkill(*g_pack, gem->level, stats.requiredAttributeSkillLevels, gem->quality) : std::nullopt;
            if (!skill) return "SkyrimPoE: 공물의 값을 읽지 못했습니다.";
            const auto minion = ProjectileRuntime::FindAimed(ProjectileRuntime::AimedAt::OwnMinion, aimOrigin, aimDir);
            if (!minion || TotemRuntime::IsTotem(minion.get())) return "SkyrimPoE: 공물로 바칠 소환수가 조준선에 없습니다.";
            const auto at = minion->GetPosition();
            const float size = minion->GetScale();
            Offering before;
            {
                std::scoped_lock lock(g_mutex);
                before = std::exchange(g_state.offering, { gem->instance, skill->spellDamageIncPct,
                    skill->durationSec * (stats.skillDurationMultiplier + stats.passiveAilments.allies.offeringDurationIncPct / 100.0) *
                        stats.slotStats[slot].supportDamage.durationMult,
                    minion->GetHandle(), at, size });
            }
            if (before.remaining > 0.0) ShatterOffering(before);
            ModelEffects::Play(ModelEffects::kOfferingRaise, at, size, Core::kOfferingRaiseSec);
            SoundEffects::Play(SoundEffects::SoundCue::OfferingRaise, at);
            // 말뚝은 소환수에게 솟아 다른 것에 가리기 쉽다. 강화가 걸린 것은 플레이어의 몸에서도 알 수 있어야 한다.
            if (const auto* player = RE::PlayerCharacter::GetSingleton())
                ModelEffects::PlayOnPlayer(ModelEffects::kAuraOn[static_cast<std::size_t>(Core::AuraTint::Green)], 0.0f, player->GetScale(), Core::kAuraOnSec);
            return {};
        }

        // 가슴 한가운데서 터지는 빛은 몸에 가린다. 보는 쪽으로 몸 두께만큼 끌어낸다.
        [[nodiscard]] RE::NiPoint3 InFrontOfBody(const RE::NiPoint3& chest, float scale)
        {
            constexpr float kBodyDepth = 24.0f;
            const auto* camera = RE::PlayerCamera::GetSingleton();
            if (!camera || !camera->cameraRoot) return chest;
            const auto out = camera->cameraRoot->world.translate - chest;
            const float length = out.Length();
            return length > 1.0f ? chest + out * (std::min(kBodyDepth * scale, length * 0.5f) / length) : chest;
        }

        // 깃발과 징표와 말뚝을 그린다. 부르는 동안만 살아 있어 끝나면 저절로 사라진다.
        void Draw(const State& state)
        {
            using ModelEffects::Owner;
            if (state.banner.remaining > 0.0) {
                const auto scale = static_cast<float>(state.banner.radius) / ModelEffects::kModelRadius;
                const float height = Core::BannerDrop(state.banner.elapsed) - Core::BannerSunk(state.banner.remaining);
                ModelEffects::Hold(Owner::Banner, 0, ModelEffects::kBannerPole, state.banner.at + RE::NiPoint3{ 0.0f, 0.0f, height }, 1.0f, state.banner.yaw);
                ModelEffects::Hold(Owner::Banner, 1, ModelEffects::kBannerGround, state.banner.at, scale);
                SoundEffects::Hold(SoundEffects::SoundCue::BannerLoop, state.banner.at);
            }
            for (const auto& mark : state.marks.All()) {
                auto* target = RE::TESForm::LookupByID<RE::Actor>(mark.actor);
                if (!target || !target->Is3DLoaded()) continue;
                const auto sigil = SigilOver(target);
                ModelEffects::Hold(Owner::Mark, mark.actor, ModelEffects::kMarkSigil, sigil.at, sigil.scale * Core::MarkScale(mark.elapsed, mark.remaining));
            }
            if (state.offering.remaining > 0.0) {
                const float buried = Core::OfferingBuried(state.offering.elapsed) * state.offering.size;
                ModelEffects::Hold(Owner::Offering, 0, ModelEffects::kOfferingSpike, state.offering.at - RE::NiPoint3{ 0.0f, 0.0f, buried }, state.offering.size);
                if (const auto* player = RE::PlayerCharacter::GetSingleton())
                    ModelEffects::Hold(Owner::Offering, 1, ModelEffects::kOfferingAura, player->GetPosition(), player->GetScale());
            }
        }
    }

    void Initialize(Core::StatEngine* engine, const Core::DataPack* pack)
    {
        g_engine = engine;
        g_pack = pack;
        Reset();
    }

    void Reset()
    {
        {
            std::scoped_lock lock(g_mutex);
            g_state = {};
            g_bannerGlory = {};
        }
        g_gloryVersion = 0;
        if (g_engine) g_engine->SetSkillBuffs({});
    }

    void ObserveAllyBuffs(Core::AllyObservations& obs)
    {
        std::scoped_lock lock(g_mutex);
        obs.hidden = g_state.hidden;
        obs.usedMarkRecently = g_state.recentMark > 0.0;
    }

    void Tick(double dt)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (player && player->IsDead()) {
            Reset();
            return;
        }
        if (!stats || stats->gemGeneration != 1 || !player || !player->Is3DLoaded() || !std::isfinite(dt) || dt <= 0.0)
            return;
        if (Blocked()) {
            Reset();
            return;
        }
        RefreshBannerGlory(*stats);

        // 엔진 조회는 잠금 밖에서 한다. 상태를 바꾸는 것은 이 스레드와 사건 함수뿐이다.
        std::vector<RE::FormID> marked;
        RE::ActorHandle minionHandle;
        RE::NiPoint3 pinnedAt;
        bool scan = false;
        {
            std::scoped_lock lock(g_mutex);
            for (const auto& mark : g_state.marks.All()) marked.push_back(mark.actor);
            minionHandle = g_state.offering.remaining > 0.0 ? g_state.offering.minion : RE::ActorHandle{};
            pinnedAt = g_state.offering.at;
            const bool wanted = stats->passiveAilments.tailwindOnStealth > 0.0 ||
                stats->passiveAilments.allies.UsesStealth();
            g_state.untilDetection -= dt;
            scan = wanted && g_state.untilDetection <= 0.0;
            if (scan) g_state.untilDetection = kDetectionInterval;
            if (!wanted) g_state.hidden = false;
        }
        std::erase_if(marked, [](RE::FormID id) {
            const auto* actor = RE::TESForm::LookupByID<RE::Actor>(id);
            return actor && !actor->IsDead() && !actor->IsDisabled() && !actor->IsDeleted();
        });
        const auto minion = minionHandle.get();
        const bool minionAlive = minion && !minion->IsDead() && !minion->IsDisabled() && !minion->IsDeleted() && minion->Is3DLoaded();
        if (minionAlive) {
            minion->StopMoving(static_cast<float>(dt));
            if (minion->GetPosition().GetDistance(pinnedAt) > 4.0f) minion->SetPosition(pinnedAt, true);
        }
        const bool hidden = scan && IsHidden(player);

        State shown;
        Core::SkillBuffs buffs;
        bool enteredStealth = false;
        std::uint64_t endedBanner = 0;
        double expiredCost = 0.0;
        const auto& a = stats->passiveAilments.allies;
        bool bannerLanded = false;
        std::optional<Offering> broken;
        {
            std::scoped_lock lock(g_mutex);
            auto& s = g_state;
            for (const auto id : marked) s.marks.Remove(id);
            s.marks.Advance(dt);
            s.recentMark = a.markMovementPct ? std::max(0.0, s.recentMark - dt) : 0.0;
            if (s.banner.remaining > 0.0) {
                bannerLanded = s.banner.elapsed < Core::kBannerLandSec && s.banner.elapsed + dt >= Core::kBannerLandSec;
                s.banner.elapsed += dt;
                s.banner.remaining -= dt;
                if (s.banner.remaining <= 0.0 || s.banner.place != Place(player)) {
                    endedBanner = s.banner.gem;
                    if (s.banner.remaining <= 0.0 && s.banner.place == Place(player)) expiredCost = s.banner.cost;
                    s.banner = {};
                }
            }
            if (s.offering.remaining > 0.0) {
                s.offering.elapsed += dt;
                s.offering.remaining -= dt;
                // 부서지는 모델은 다 솟은 자세에서 시작하므로, 솟는 사이에 죽었으면 다 솟은 뒤에 부순다.
                const bool lost = s.offering.minion == minionHandle && !minionAlive && s.offering.elapsed >= Core::kOfferingRiseSec;
                if (s.offering.remaining <= 0.0 || lost) broken = std::exchange(s.offering, {});
            }
            if (scan) s.hidden = hidden;
            enteredStealth = s.stealth.Advance(s.hidden, dt);
            if (enteredStealth) s.tailwind.Gain(stats->passiveAilments.tailwindOnStealth);
            s.insideBanner = s.banner.Covers(player);
            buffs.tailwind = s.tailwind.Stacks();
            s.banner.linger = Core::BannerLingerRemaining(s.banner.linger, a.bannerLingerSeconds, s.insideBanner, dt);
            if (s.insideBanner || s.banner.linger > 0.0) buffs.banner = s.banner.buff;
            if (s.offering.remaining > 0.0) buffs.offeringSpellDamageIncPct = s.offering.spellDamageIncPct;
            buffs.marks = !s.marks.All().empty();
            buffs.freezingMarkColdGainPct = s.marks.ColdGainPct();
            shown = s;
            s.spentMarks.clear();
        }
        g_engine->SetSkillBuffs(buffs);
        if (endedBanner) {
            PassiveRuntime::SetBannerPlanted(*stats, endedBanner, false, expiredCost);
            ModelEffects::Drop(ModelEffects::Owner::Banner, 0);
            ModelEffects::Drop(ModelEffects::Owner::Banner, 1);
        }
        if (bannerLanded) CameraShake::Play(Core::ShakeKind::BannerPlant, shown.banner.at);
        if (broken) ShatterOffering(*broken);
        if (enteredStealth && a.stealthRechargeSeconds > 0.0)
            Core::GetPlayerEnergyShield().ReduceRechargeDelay(a.stealthRechargeSeconds);
        if (enteredStealth && stats->passiveAilments.tailwindOnStealth > 0.0) {
            ModelEffects::PlayOnPlayer(ModelEffects::kTailwind, 0.0f, player->GetScale(), Core::kTailwindSec);
            SoundEffects::Play(SoundEffects::SoundCue::Tailwind, player->GetPosition());
        }
        for (const auto& mark : shown.spentMarks) {
            ModelEffects::Drop(ModelEffects::Owner::Mark, mark.actor);
            ModelEffects::Play(ModelEffects::kMarkBurst, InFrontOfBody(mark.at, mark.scale), mark.scale, Core::kMarkBurstSec);
        }
        Draw(shown);
    }

    Core::FreezeMarkHit BeforeFreeze(RE::FormID actor)
    {
        std::scoped_lock lock(g_mutex);
        return g_state.marks.BeforeFreeze(actor);
    }

    void OnFreeze(RE::Actor* target, Core::FreezeMarkHit hit, std::uint64_t generation)
    {
        if (!target || !hit.serial) return;
        const auto id = target->GetFormID();
        const auto chest = ProjectileGeometry::ActorAimCenter(target);
        const auto scale = Core::MarkBurstScale(SigilOver(target).at.z - chest.z);
        {
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration() || !g_state.marks.ConsumeFreeze(id, hit)) return;
            g_state.spentMarks.push_back({id, chest, scale});
        }
        SoundEffects::Play(SoundEffects::SoundCue::MarkActivate, chest);
    }

    void OnHit(const PassiveRuntime::HitReport& hit)
    {
        if (!hit.target || !hit.stats || hit.generation != CombatHooks::CombatGeneration()) return;
        SwordSkillRuntime::OnHit(hit);
        const auto id = hit.target->GetFormID();
        const auto chest = ProjectileGeometry::ActorAimCenter(hit.target);
        bool activated = false;
        BannerGlory banner;
        {
            std::scoped_lock lock(g_mutex);
            activated = hit.critical && g_state.marks.ConsumeCrit(id);
            if (activated) g_state.spentMarks.push_back({ id, chest, Core::MarkBurstScale(SigilOver(hit.target).at.z - chest.z) });
            if (hit.attack) banner = g_bannerGlory;
        }
        if (banner.gem && !SkillExecution::WasHostileOnFirstHit(id)) banner = {};  // 영광은 적에게서만 얻는다
        if (!activated && !banner.gem) return;
        const auto rarity = RarityOf(hit.target);
        const bool unique = SkillExecution::IsBossOrDragon(hit.target);
        if (activated) {
            PassiveRuntime::GainCharge(*hit.stats, Core::ChargeKind::Frenzy, Core::MarkFrenzyCharges(rarity, unique), hit.generation);
            SoundEffects::Play(SoundEffects::SoundCue::MarkActivate, chest);
        }
        if (banner.gem) {
            const double amount = banner.perPower * Core::MonsterPower(rarity, unique) * (unique ? banner.uniqueMult : 1.0);
            if (const auto current = g_engine ? g_engine->GetSnapshot() : nullptr)
                PassiveRuntime::GainGlory(*current, amount, hit.generation, banner.gem, id,
                    Core::GlorySource::Skill, hit.stats);
        }
    }

    void OnIncomingHit(const Core::StatSnapshot& stats, RE::FormID attacker, std::uint64_t generation)
    {
        if (generation != CombatHooks::CombatGeneration()) return;
        {
            std::scoped_lock lock(g_mutex);
            g_state.tailwind.Lose();
        }
        if (stats.passiveAilments.gloryWhenHit > 0.0 && g_engine) {
            if (const auto current = g_engine->GetSnapshot())
                PassiveRuntime::GainGlory(*current, stats.passiveAilments.gloryWhenHit, generation, 0, attacker,
                    Core::GlorySource::Struck, &stats);
        }
    }

    void OnKill(std::uint64_t generation)
    {
        // 징표는 여기서 지우지 않는다. 죽음은 피해를 주는 도중에 알려지므로, 그 적중이 치명타면 뒤이은 OnHit가 징표를 발동시킨다.
        // 남은 징표는 Tick이 죽은 적에게서 지운다.
        if (const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr; stats && stats->passiveAilments.gloryOnKill > 0.0)
            PassiveRuntime::GainGlory(*stats, stats->passiveAilments.gloryOnKill, generation);
    }

    void OnWarcry(std::uint64_t generation)
    {
        const auto stats = g_engine ? g_engine->GetSnapshot() : nullptr;
        if (!stats || generation != CombatHooks::CombatGeneration()) return;
        if (stats->passiveAilments.allies.warcryCleanse) AilmentRuntime::ClearPlayerDamagingAilments(true);
        if (stats->passiveAilments.gloryOnWarcry > 0.0)
            PassiveRuntime::GainGlory(*stats, stats->passiveAilments.gloryOnWarcry, generation);
    }

    bool IsMarked(RE::FormID actor)
    {
        std::scoped_lock lock(g_mutex);
        return std::ranges::any_of(g_state.marks.All(), [actor](const auto& mark) { return mark.actor == actor; });
    }

    double MarkCritBonusPct(RE::FormID actor)
    {
        std::scoped_lock lock(g_mutex);
        return g_state.marks.CritBonusPct(actor);
    }

    double AllyBannerFactor(RE::Actor* ally, const Core::StatSnapshot& stats)
    {
        std::scoped_lock lock(g_mutex);
        return ally && !stats.passiveAilments.equipment.noAllyAuras && g_state.banner.Covers(ally) ?
            Core::BannerDamageFactor(g_state.banner.buff, stats.passiveAilments) : 1.0;
    }

    std::string WhyNotReady(Core::PowerKind kind, std::uint8_t slot, const Core::StatSnapshot& stats)
    {
        if (kind != Core::PowerKind::Banner) return {};
        const auto& skill = stats.slotStats[slot];
        if (!skill.auraActive) return "SkyrimPoE: 먼저 스킬 칸에서 깃발을 켜세요.";
        const double glory = PassiveRuntime::GloryForSkill(skill.gemInstanceId);
        return glory < skill.gloryCost ? std::format("SkyrimPoE: 깃발의 영광이 부족합니다 ({:.0f}/{:.0f}).", std::floor(glory), skill.gloryCost)
                                       : std::string{};
    }

    std::string Use(Core::PowerKind kind, std::uint8_t slot, const Core::StatSnapshot& stats,
        const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!g_pack || !player || !player->Is3DLoaded() || Blocked()) return "SkyrimPoE: 지금은 쓸 수 없습니다.";
        switch (kind) {
        case Core::PowerKind::Banner: return PlantBanner(slot, stats, player);
        case Core::PowerKind::FreezingMark:
        case Core::PowerKind::Mark: return ApplyMark(slot, stats, aimOrigin, aimDir);
        case Core::PowerKind::Offering: return RaiseOffering(slot, stats, aimOrigin, aimDir);
        default: return "SkyrimPoE: 이 젬의 실행기가 연결되지 않았습니다.";
        }
    }

    View GetView()
    {
        std::scoped_lock lock(g_mutex);
        const auto minion = g_state.offering.minion.get();
        return { g_state.tailwind.Stacks(), g_state.banner.gem, g_state.banner.remaining, g_state.banner.radius, g_state.insideBanner,
            g_state.insideBanner ? 0.0 : g_state.banner.linger,
            g_state.offering.gem, g_state.offering.remaining, minion ? minion->GetFormID() : 0, g_state.marks.All(),
            g_state.marks.ColdRemaining(), g_state.marks.ColdGainPct() };
    }
}
