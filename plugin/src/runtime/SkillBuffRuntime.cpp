#include "PCH.h"
#include "runtime/RetinueRuntime.h"
#include "runtime/SkillBuffRuntime.h"

#include "core/BuffShow.h"
#include "core/RetinueSkills.h"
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
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/SpiritRuntime.h"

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
            Core::BannerClock clock;
            float yaw = 0.0f;
            double cost = 0.0;
            std::uint64_t run = 0;

            [[nodiscard]] bool Covers(Location here, const RE::NiPoint3& point) const
            {
                return clock.remaining > 0.0 && here == place && point.GetDistance(at) <= radius;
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
            Location place;
            std::uint64_t run{};

            [[nodiscard]] bool InScene(Location here, std::uint64_t currentRun) const noexcept
            {
                return place.id && place == here && run == currentRun;
            }
        };

        // 소모된 징표가 떠 있던 적과, 표식이 내려와 터질 가슴
        struct SpentMark
        {
            RE::FormID actor = 0;
            RE::ActorHandle target;
            RE::NiPoint3 at;
            bool freezing = false;
        };

        struct State
        {
            Core::Tailwind tailwind;
            Core::StealthEntry stealth;
            Core::BowMarks marks;
            std::array<Banner, Core::kBannerIds.size()> banners{};
            Offering offering;
            bool hidden = false;
            double untilDetection = 0.0;
            double recentMark = 0.0;
            std::vector<SpentMark> spentMarks;  // 다음 갱신에 그린다
        };

        // 깃발의 영광은 공격이 맞을 때마다 센다. 젬 값은 스냅숏이 바뀔 때만 다시 읽는다.
        struct BannerGlory
        {
            std::uint64_t gem = 0;
            double perPower = 0.0;
            double uniqueMult = 1.0;
            std::size_t kind{};
        };

        std::mutex g_mutex;
        State g_state;
        // A planted aura is unique by banner type, but glory belongs to an instance.
        // Keep every active source even if two slots contain the same banner type.
        using BannerSources = std::array<BannerGlory, Core::kSkillSlotCount>;
        BannerSources g_bannerGlory{};
        std::optional<std::uint64_t> g_gloryVersion;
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
            {
                std::scoped_lock lock(g_mutex);
                if (stats.version == g_gloryVersion) return;
            }
            const auto generation = CombatHooks::CombatGeneration();
            BannerSources found{};
            bool retry = false;
            for (std::size_t i = 0; i < stats.slotStats.size(); ++i) {
                const auto& slot = stats.slotStats[i];
                const auto index = Core::BannerIndex(slot.gemId);
                if (!index || !slot.auraActive || !(slot.gloryCost > 0)) continue;
                const auto gem = GemIn(static_cast<std::uint8_t>(i), stats);
                if (!gem || !g_pack) {
                    retry = true;
                    continue;
                }
                const auto skill = Core::ReadBannerSkill(*g_pack, slot.gemId, gem->level,
                    stats.requiredAttributeSkillLevels, gem->quality);
                if (skill) found[i] = { gem->instance, skill->gloryPerPower, skill->uniqueGloryMult, *index };
            }
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration()) return;
            if (retry) return;  // 못 읽은 젬을 빠진 것으로 보면 꽂아 둔 깃발이 사라진다. 다음 갱신에 다시 읽는다
            g_gloryVersion = stats.version;
            g_bannerGlory = found;
        }

        // 넓은 천이 적과 조준점을 가리지 않게 카메라가 선 쪽의 반대편 옆에 꽂는다. 그쪽이 벽이나 낭떠러지면 다른 쪽, 둘 다 막혔으면 발밑이다.
        [[nodiscard]] RE::NiPoint3 BannerSpot(RE::PlayerCharacter* player, std::size_t kind)
        {
            constexpr float kAside = 95.0f, kAhead = 120.0f, kHalfCloth = 42.0f, kNearest = 60.0f, kWaist = 60.0f, kStep = 40.0f;
            const auto feet = player->GetPosition();
            const float facing = player->GetAngleZ();
            const RE::NiPoint3 forward{ std::sin(facing), std::cos(facing), 0.0f };
            const RE::NiPoint3 right{ forward.y, -forward.x, 0.0f };
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto view = camera && camera->cameraRoot ? camera->cameraRoot->world.translate - feet : RE::NiPoint3{};
            const float first = view.x * right.x + view.y * right.y >= 0.0f ? -1.0f : 1.0f;
            // Preserve War Banner's camera-aware default. The two other banners
            // favour the opposite shoulder and the rear, so they can coexist.
            const float prefer = kind == 1 ? -first : first;
            for (const float side : { prefer, -prefer }) {
                auto away = forward * (kind == 2 ? -kAhead : kAhead) + right * (side * kAside);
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
            if (auto why = WhyNotReady(Core::PowerKind::Banner, slot, stats); !why.empty()) return why;
            const auto generation = CombatHooks::CombatGeneration();
            const auto& active = stats.slotStats[slot];
            const auto index = Core::BannerIndex(active.gemId);
            const auto gem = GemIn(slot, stats);
            const auto skill = gem ? Core::ReadBannerSkill(*g_pack, active.gemId, gem->level,
                stats.requiredAttributeSkillLevels, gem->quality) : std::nullopt;
            if (!index || !skill || skill->gloryCost != active.gloryCost) return POE_MOD_TITLE ": 깃발의 값을 읽지 못했습니다.";
            const auto at = BannerSpot(player, *index);
            const auto place = Place(player);
            const auto run = MapDeviceRuntime::GetActiveRunId();
            const float yaw = -player->GetAngleZ();
            const double radius = skill->radiusPoe * Core::kPoe2ToSkyrimDistanceScale * active.areaMult;
            const auto& a = stats.passiveAilments.allies;
            const auto duration = skill->durationSec * (stats.skillDurationMultiplier + a.bannerDurationIncPct / 100.0) *
                active.supportDamage.durationMult;
            if (!place.id || !std::isfinite(radius) || !std::isfinite(duration) || !(radius > 0 && duration > 0) ||
                !std::isfinite(at.Length()) || Blocked() || !g_engine || g_engine->GetSnapshot().get() != &stats)
                return POE_MOD_TITLE ": 지금은 깃발을 설치할 수 없습니다.";
            if (!PassiveRuntime::SpendGlory(stats, gem->instance, generation)) return POE_MOD_TITLE ": 깃발의 영광이 부족합니다.";
            std::uint64_t replaced{};
            {
                std::scoped_lock lock(g_mutex);
                if (generation != CombatHooks::CombatGeneration()) return POE_MOD_TITLE ": 깃발 설치가 취소됐습니다.";
                auto& banner = g_state.banners[*index];
                replaced = banner.gem;
                banner = { gem->instance, skill->buff, at, place, radius, { duration }, yaw, active.gloryCost, run };
            }
            if (replaced && replaced != gem->instance) PassiveRuntime::SetBannerPlanted(stats, replaced, false);
            PassiveRuntime::SetBannerPlanted(stats, gem->instance, true);
            PassiveRuntime::QueueInstantRecovery(stats.poeMaxLife * a.bannerLifePct / 100.0,
                stats.bloodMagic ? 0.0 : stats.poeMaxMana * a.bannerManaPct / 100.0, generation);
            if (a.bannerCleanse) AilmentRuntime::ClearPlayerDamagingAilments(false);
            ModelEffects::Play(ModelEffects::kBanners[*index].plant, at, static_cast<float>(radius) / ModelEffects::kModelRadius, Core::kBannerPlantSec);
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
            // 넘어진 몸은 선 키만큼 위가 비어 있다. 가슴에서 재어 몸을 따라가게 한다.
            const float above = std::max(0.0f, height - ModelEffects::ChestHeight(*target)) + 46.0f;
            return { ModelEffects::BodyCenter(*target) + RE::NiPoint3{ 0.0f, 0.0f, above }, std::clamp(height / 128.0f, 0.8f, 2.2f) };
        }

        [[nodiscard]] std::string ApplyMarkTo(RE::Actor* target, const SlottedGem& gem,
            const Core::ComputedSkillStats& slotStats, const Core::StatSnapshot& stats, std::uint64_t generation)
        {
            if (!target || !g_pack || generation != CombatHooks::CombatGeneration()) return POE_MOD_TITLE ": 징표를 걸 수 없습니다.";
            const auto kind = Core::PowerKindOf(slotStats.gemId);
            const auto& a = stats.passiveAilments.allies;
            const auto duration = stats.skillDurationMultiplier * slotStats.supportDamage.durationMult;
            const auto markDuration = duration + a.markDurationIncPct / 100.0 * slotStats.supportDamage.durationMult;
            std::optional<Core::FreezingMarkSkill> freezing;
            Core::MarkSkill skill;
            if (kind == Core::PowerKind::FreezingMark) {
                freezing = Core::ReadFreezingMarkSkill(*g_pack, gem.level, stats.requiredAttributeSkillLevels, gem.quality);
                if (!freezing) return POE_MOD_TITLE ": 동결의 징표 값을 읽지 못했습니다.";
                skill.durationSec = freezing->durationSec;
                freezing->buffDurationSec *= duration;
            } else {
                const auto sniper = Core::ReadMarkSkill(*g_pack, gem.level, stats.requiredAttributeSkillLevels, gem.quality);
                if (!sniper || kind != Core::PowerKind::Mark) return POE_MOD_TITLE ": 징표의 값을 읽지 못했습니다.";
                skill = *sniper;
            }
            const auto limit = 1u + static_cast<unsigned>(std::clamp(stats.passiveAilments.additionalMarks, 0.0, 10.0));
            {
                std::scoped_lock lock(g_mutex);
                if (generation != CombatHooks::CombatGeneration() || !g_state.marks.Apply(target->GetFormID(), skill.durationSec * markDuration,
                        skill.critBonusPct, limit, freezing)) return POE_MOD_TITLE ": 징표를 걸 수 없습니다.";
                if (a.markMovementPct) g_state.recentMark = Core::kRecentlySeconds;
            }
            RetinueRuntime::ClearPredatorMark(target->GetFormID(), generation);
            SoundEffects::Play(SoundEffects::SoundCue::MarkCast, ProjectileGeometry::ActorAimCenter(target));
            return {};
        }

        [[nodiscard]] std::string ApplyMark(std::uint8_t slot, const Core::StatSnapshot& stats,
            const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
        {
            const auto gem = GemIn(slot, stats);
            if (!gem) return POE_MOD_TITLE ": 징표의 값을 읽지 못했습니다.";
            const auto& slotStats = stats.slotStats[slot];
            const auto target = ProjectileRuntime::FindAimed(ProjectileRuntime::AimedAt::Enemy, aimOrigin, aimDir);
            if (!target) return POE_MOD_TITLE ": 징표를 걸 적이 조준선에 없습니다.";
            return ApplyMarkTo(target.get(), *gem, slotStats, stats, CombatHooks::CombatGeneration());
        }

        // 서 있던 말뚝을 치우고, 그 자세에서 부서지는 모델로 바꾼다.
        void ShatterOffering(const Offering& offering)
        {
            ModelEffects::Drop(ModelEffects::Owner::Offering, 0);
            ModelEffects::Drop(ModelEffects::Owner::Offering, 1);
            if (!offering.InScene(Place(RE::PlayerCharacter::GetSingleton()), MapDeviceRuntime::GetActiveRunId())) return;
            ModelEffects::Play(ModelEffects::kOfferingBreak, offering.at, offering.size, Core::kOfferingBreakSec);
            SoundEffects::Play(SoundEffects::SoundCue::OfferingBreak, offering.at);
        }

        [[nodiscard]] std::string RaiseOffering(std::uint8_t slot, const Core::StatSnapshot& stats,
            const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
        {
            const auto gem = GemIn(slot, stats);
            const auto skill = gem ? Core::ReadOfferingSkill(*g_pack, gem->level, stats.requiredAttributeSkillLevels, gem->quality) : std::nullopt;
            if (!skill) return POE_MOD_TITLE ": 공물의 값을 읽지 못했습니다.";
            const auto minion = ProjectileRuntime::FindAimed(ProjectileRuntime::AimedAt::OwnMinion, aimOrigin, aimDir);
            if (!minion || TotemRuntime::IsTotem(minion.get())) return POE_MOD_TITLE ": 공물로 바칠 소환수가 조준선에 없습니다.";
            const auto here = Place(RE::PlayerCharacter::GetSingleton());
            const auto run = MapDeviceRuntime::GetActiveRunId();
            if (!here.id || here != Place(minion.get())) return POE_MOD_TITLE ": 같은 장소에 있는 소환수를 겨누세요.";
            const auto at = minion->GetPosition();
            const float size = minion->GetScale();
            Offering before;
            {
                std::scoped_lock lock(g_mutex);
                before = std::exchange(g_state.offering, { gem->instance, skill->spellDamageIncPct,
                    skill->durationSec * (stats.skillDurationMultiplier + stats.passiveAilments.allies.offeringDurationIncPct / 100.0) *
                        stats.slotStats[slot].supportDamage.durationMult,
                    minion->GetHandle(), at, size, 0.0, here, run });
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
            const Banner* nearest = nullptr;
            const auto* observer = RE::PlayerCharacter::GetSingleton();
            const auto feet = observer ? observer->GetPosition() : RE::NiPoint3{};
            for (std::size_t i = 0; i < state.banners.size(); ++i) {
                const auto& banner = state.banners[i];
                if (!(banner.clock.remaining > 0)) continue;
                const auto scale = static_cast<float>(banner.radius) / ModelEffects::kModelRadius;
                const float height = Core::BannerDrop(banner.clock.elapsed) - Core::BannerSunk(banner.clock.remaining);
                ModelEffects::Hold(Owner::Banner, i * 2, ModelEffects::kBanners[i].pole,
                    banner.at + RE::NiPoint3{ 0, 0, height }, 1.0f, banner.yaw);
                ModelEffects::Hold(Owner::Banner, i * 2 + 1, ModelEffects::kBanners[i].ground, banner.at, scale);
                if (!nearest || banner.at.GetDistance(feet) < nearest->at.GetDistance(feet)) nearest = &banner;
            }
            if (nearest) SoundEffects::Hold(SoundEffects::SoundCue::BannerLoop, nearest->at);
            for (const auto& mark : state.marks.All()) {
                auto* target = RE::TESForm::LookupByID<RE::Actor>(mark.actor);
                if (!target || !target->Is3DLoaded()) continue;
                const auto sigil = SigilOver(target);
                ModelEffects::Hold(Owner::Mark, mark.actor,
                    state.marks.Freezing(mark.actor) ? ModelEffects::kIceMark : ModelEffects::kMarkSigil, sigil.at, sigil.scale * Core::MarkScale(mark.elapsed, mark.remaining));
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
        std::array<std::uint64_t, Core::kBannerIds.size()> planted{};
        {
            std::scoped_lock lock(g_mutex);
            for (std::size_t i = 0; i < planted.size(); ++i) planted[i] = g_state.banners[i].gem;
            g_state = {};
            g_bannerGlory = {};
            g_gloryVersion.reset();
        }
        for (const auto instance : planted) if (instance) PassiveRuntime::EndGloryEffect(instance);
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
        Offering currentOffering;
        bool scan = false;
        {
            std::scoped_lock lock(g_mutex);
            for (const auto& mark : g_state.marks.All()) marked.push_back(mark.actor);
            currentOffering = g_state.offering;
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
        // A commanded actor can follow the player through a door or cease to
        // belong to the player. Never move that actor to an old cell's coordinates.
        const auto here = Place(player);
        const auto run = MapDeviceRuntime::GetActiveRunId();
        const auto minion = currentOffering.minion.get();
        const bool offeringHere = currentOffering.InScene(here, run);
        const bool minionAlive = offeringHere && ProjectileRuntime::IsOfferingTarget(
            player, minion.get(), stats->passiveAilments.choiceRules) && Place(minion.get()) == here;
        if (minionAlive && currentOffering.remaining > dt) {
            const auto& pinnedAt = currentOffering.at;
            minion->StopMoving(static_cast<float>(dt));
            if (minion->GetPosition().GetDistance(pinnedAt) > 4.0f) minion->SetPosition(pinnedAt, true);
        }
        const bool hidden = scan && (DaggerSkillRuntime::Hidden() || IsHidden(player));

        State shown;
        Core::SkillBuffs buffs;
        bool enteredStealth = false;
        std::array<std::uint64_t, Core::kBannerIds.size()> endedBanner{};
        std::array<double, Core::kBannerIds.size()> expiredCost{};
        const auto position = player->GetPosition();
        const auto& a = stats->passiveAilments.allies;
        std::array<bool, Core::kBannerIds.size()> bannerLanded{};
        std::optional<Offering> broken;
        {
            std::scoped_lock lock(g_mutex);
            auto& s = g_state;
            for (const auto id : marked) s.marks.Remove(id);
            s.marks.Advance(dt);
            s.recentMark = a.markMovementPct ? std::max(0.0, s.recentMark - dt) : 0.0;
            for (std::size_t i = 0; i < s.banners.size(); ++i) {
                auto& banner = s.banners[i];
                if (!banner.gem) continue;
                const auto elapsed = banner.clock.elapsed;
                const bool hereAndActive = banner.place == here && banner.run == run &&
                    std::ranges::any_of(g_bannerGlory, [&](const auto& source) {
                        return source.gem == banner.gem && source.kind == i;
                    });
                const auto status = banner.clock.Advance(dt, hereAndActive, banner.Covers(here, position), a.bannerLingerSeconds);
                if (status != Core::BannerClock::Result::Active) {
                    endedBanner[i] = banner.gem;
                    if (status == Core::BannerClock::Result::Expired) expiredCost[i] = banner.cost;
                    banner = {};
                    continue;
                }
                bannerLanded[i] = elapsed < Core::kBannerLandSec && banner.clock.elapsed >= Core::kBannerLandSec;
                if (banner.clock.inside || banner.clock.linger > 0) buffs.banner.Include(banner.buff);
            }
            if (s.offering.remaining > 0.0) {
                s.offering.elapsed += dt;
                s.offering.remaining -= dt;
                // 부서지는 모델은 다 솟은 자세에서 시작하므로, 솟는 사이에 죽었으면 다 솟은 뒤에 부순다.
                const bool lost = s.offering.minion == currentOffering.minion && !minionAlive &&
                    (!offeringHere || s.offering.elapsed >= Core::kOfferingRiseSec);
                if (s.offering.remaining <= 0.0 || lost) broken = std::exchange(s.offering, {});
            }
            if (scan) s.hidden = hidden;
            enteredStealth = s.stealth.Advance(s.hidden, dt);
            if (enteredStealth) s.tailwind.Gain(stats->passiveAilments.tailwindOnStealth);
            buffs.tailwind = s.tailwind.Stacks();
            if (s.offering.remaining > 0.0) buffs.offeringSpellDamageIncPct = s.offering.spellDamageIncPct;
            buffs.marks = !s.marks.All().empty();
            buffs.freezingMarkColdGainPct = s.marks.ColdGainPct();
            shown = s;
            s.spentMarks.clear();
        }
        SwordSkillRuntime::ApplyAttackBuffs(buffs);
        SpiritRuntime::ApplyBuffs(buffs);
        buffs.marks = buffs.marks || RetinueRuntime::HasPredatorMark();
        g_engine->SetSkillBuffs(buffs);
        for (std::size_t i = 0; i < endedBanner.size(); ++i) {
            if (endedBanner[i]) {
                PassiveRuntime::SetBannerPlanted(*stats, endedBanner[i], false, expiredCost[i]);
                ModelEffects::Drop(ModelEffects::Owner::Banner, i * 2);
                ModelEffects::Drop(ModelEffects::Owner::Banner, i * 2 + 1);
                if (i) ModelEffects::Drop(ModelEffects::Owner::Banner, 10 + i);
            }
            if (bannerLanded[i]) CameraShake::Play(Core::ShakeKind::BannerPlant, shown.banners[i].at);
        }
        if (broken) ShatterOffering(*broken);
        if (enteredStealth && a.stealthRechargeSeconds > 0.0)
            Core::GetPlayerEnergyShield().ReduceRechargeDelay(a.stealthRechargeSeconds);
        if (enteredStealth && stats->passiveAilments.tailwindOnStealth > 0.0) {
            ModelEffects::PlayOnPlayer(ModelEffects::kTailwind, 0.0f, player->GetScale(), Core::kTailwindSec);
            SoundEffects::Play(SoundEffects::SoundCue::Tailwind, player->GetPosition());
        }
        for (const auto& mark : shown.spentMarks) {
            ModelEffects::Drop(ModelEffects::Owner::Mark, mark.actor);
            // 타격은 다른 스레드에서 처리될 수 있으므로 뼈의 자리는 여기서 읽는다.
            const auto target = mark.target.get();
            const float scale = target && target->Is3DLoaded() ? Core::MarkBurstScale(SigilOver(target.get()).at.z - mark.at.z) : 1.0f;
            ModelEffects::Play(mark.freezing ? ModelEffects::kIceMarkBurst : ModelEffects::kMarkBurst, InFrontOfBody(mark.at, scale),
                scale, mark.freezing ? Core::kIceMarkBurstSec : Core::kMarkBurstSec);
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
        {
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration() || !g_state.marks.ConsumeFreeze(id, hit)) return;
            g_state.spentMarks.push_back({ id, target->GetHandle(), chest, true });
        }
        SoundEffects::Play(SoundEffects::SoundCue::IceMarkBurst, chest);
    }

    void OnHit(const PassiveRuntime::HitReport& hit)
    {
        if (!hit.target || !hit.stats || hit.generation != CombatHooks::CombatGeneration()) return;
        SwordSkillRuntime::OnHit(hit);
        DaggerSkillRuntime::OnHit(hit);
        SpiritRuntime::OnHit(hit);
        const auto id = hit.target->GetFormID();
        const auto chest = ProjectileGeometry::ActorAimCenter(hit.target);
        bool activated = false;
        BannerSources banners{};
        {
            std::scoped_lock lock(g_mutex);
            activated = hit.critical && g_state.marks.ConsumeCrit(id);
            if (activated) g_state.spentMarks.push_back({ id, hit.target->GetHandle(), chest });
            if (hit.attack) banners = g_bannerGlory;
        }
        const bool gain = std::ranges::any_of(banners, [](const auto& banner) { return banner.gem != 0; }) &&
            SkillExecution::WasHostileOnFirstHit(id);
        if (!activated && !gain) return;
        const auto rarity = RarityOf(hit.target);
        const bool unique = SkillExecution::IsBossOrDragon(hit.target);
        if (activated) {
            PassiveRuntime::GainCharge(*hit.stats, Core::ChargeKind::Frenzy, Core::MarkFrenzyCharges(rarity, unique), hit.generation);
            SoundEffects::Play(SoundEffects::SoundCue::MarkActivate, chest);
        }
        if (!gain || !g_engine) return;
        const auto current = g_engine->GetSnapshot();
        if (!current || current->gemGeneration != 1) return;
        for (const auto& banner : banners) {
            if (!banner.gem) continue;
            const auto slot = std::ranges::find(current->slotStats, banner.gem, &Core::ComputedSkillStats::gemInstanceId);
            if (slot == current->slotStats.end() || !slot->auraActive || slot->gemId != Core::kBannerIds[banner.kind]) continue;
            const double amount = banner.perPower * Core::MonsterPower(rarity, unique) * (unique ? banner.uniqueMult : 1.0);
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

    void OnShroud(const Core::StatSnapshot& stats, std::uint64_t generation)
    {
        // A follow-up attack can end stealth before the next Skyrim detection
        // sample. Use the same entry gate as crouching so it cannot proc twice.
        {
            std::scoped_lock lock(g_mutex);
            if (generation != CombatHooks::CombatGeneration()) return;
            g_state.hidden = true;
            g_state.untilDetection = 0;
            if (!g_state.stealth.Advance(true, 0.0)) return;
            g_state.tailwind.Gain(stats.passiveAilments.tailwindOnStealth);
        }
        const auto seconds = stats.passiveAilments.allies.stealthRechargeSeconds;
        if (seconds > 0.0) Core::GetPlayerEnergyShield().ReduceRechargeDelay(seconds);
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

    void OnPredatorMark(const Core::Retinue::PredatorMark& mark, const Core::StatSnapshot& stats,
        std::uint64_t generation)
    {
        std::scoped_lock lock(g_mutex);
        if (generation != CombatHooks::CombatGeneration()) return;
        mark.ReplaceBowMark(g_state.marks);
        if (stats.passiveAilments.allies.markMovementPct) g_state.recentMark = Core::kRecentlySeconds;
    }

    bool TriggerMark(RE::Actor* target, const Core::GemInstance& child, const Core::StatSnapshot& stats,
        std::uint64_t generation)
    {
        const auto it = stats.triggeredSpellStats.find(child.instanceId);
        if (it == stats.triggeredSpellStats.end() || child.gemId != it->second.gemId ||
            !Core::IsMarkPower(Core::PowerKindOf(child.gemId))) return false;
        const SlottedGem gem{ child.instanceId, child.level, stats.SkillQuality(child.quality) };
        return ApplyMarkTo(target, gem, it->second, stats, generation).empty();
    }

    bool IsMarked(RE::FormID actor)
    {
        if (actor && RetinueRuntime::HasPredatorMark(actor)) return true;
        std::scoped_lock lock(g_mutex);
        return std::ranges::any_of(g_state.marks.All(), [actor](const auto& mark) { return mark.actor == actor; });
    }

    double MarkCritBonusPct(RE::FormID actor)
    {
        std::scoped_lock lock(g_mutex);
        return g_state.marks.CritBonusPct(actor);
    }

    Core::BannerBuff AllyBannerBuff(RE::Actor* ally, const Core::StatSnapshot& stats, const RE::NiPoint3* at)
    {
        Core::BannerBuff result;
        if (!ally || stats.gemGeneration != 1 || stats.passiveAilments.equipment.noAllyAuras) return result;
        const auto here = Place(ally);
        const auto position = at ? *at : ally->GetPosition();
        // The main-thread tick checks map epochs. Combat hooks must not acquire
        // MapDeviceRuntime's lock to sample an ally while resolving damage.
        std::scoped_lock lock(g_mutex);
        for (std::size_t i = 0; i < g_state.banners.size(); ++i) {
            const auto& banner = g_state.banners[i];
            if (!banner.gem || !banner.Covers(here, position)) continue;
            const auto slot = std::ranges::find(stats.slotStats, banner.gem, &Core::ComputedSkillStats::gemInstanceId);
            if (slot != stats.slotStats.end() && slot->auraActive && slot->gemId == Core::kBannerIds[i])
                result.Include(banner.buff);
        }
        return result;
    }

    double AllyBannerDefences(RE::Actor* ally, const Core::StatSnapshot& stats)
    {
        return AllyBannerBuff(ally, stats).Defences(Core::BannerEffect(stats.passiveAilments));
    }

    double AllyBannerFactor(RE::Actor* ally, const Core::StatSnapshot& stats)
    {
        return Core::BannerDamageFactor(AllyBannerBuff(ally, stats), stats.passiveAilments);
    }

    std::string WhyNotReady(Core::PowerKind kind, std::uint8_t slot, const Core::StatSnapshot& stats)
    {
        if (kind != Core::PowerKind::Banner) return {};
        if (slot >= stats.slotStats.size() || !Core::BannerIndex(stats.slotStats[slot].gemId))
            return POE_MOD_TITLE ": 깃발의 스킬 칸을 확인하세요.";
        const auto& skill = stats.slotStats[slot];
        if (!skill.auraActive) return POE_MOD_TITLE ": 먼저 스킬 칸에서 깃발을 켜세요.";
        if (!skill.gemInstanceId || !(skill.gloryCost > 0)) return POE_MOD_TITLE ": 깃발의 영광 비용을 확인하세요.";
        const double glory = PassiveRuntime::GloryForSkill(skill.gemInstanceId);
        return glory < skill.gloryCost ? std::format(POE_MOD_TITLE ": 깃발의 영광이 부족합니다 ({:.0f}/{:.0f}).", std::floor(glory), skill.gloryCost)
                                       : std::string{};
    }

    std::string Use(Core::PowerKind kind, std::uint8_t slot, const Core::StatSnapshot& stats,
        const RE::NiPoint3& aimOrigin, const RE::NiPoint3& aimDir)
    {
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!g_pack || !player || !player->Is3DLoaded() || Blocked()) return POE_MOD_TITLE ": 지금은 쓸 수 없습니다.";
        switch (kind) {
        case Core::PowerKind::Banner: return PlantBanner(slot, stats, player);
        case Core::PowerKind::FreezingMark:
        case Core::PowerKind::Mark: return ApplyMark(slot, stats, aimOrigin, aimDir);
        case Core::PowerKind::Offering: return RaiseOffering(slot, stats, aimOrigin, aimDir);
        default: return POE_MOD_TITLE ": 이 젬의 실행기가 연결되지 않았습니다.";
        }
    }

    View GetView()
    {
        std::scoped_lock lock(g_mutex);
        const auto minion = g_state.offering.minion.get();
        const auto& war = g_state.banners.front();
        View view{ g_state.tailwind.Stacks(), war.gem, war.clock.remaining, war.radius, war.clock.inside,
            war.clock.inside ? 0.0 : war.clock.linger, g_state.offering.gem, g_state.offering.remaining,
            minion ? minion->GetFormID() : 0, g_state.marks.All(), g_state.marks.ColdRemaining(), g_state.marks.ColdGainPct() };
        for (std::size_t i = 0; i < g_state.banners.size(); ++i) {
            const auto& banner = g_state.banners[i];
            view.banners[i] = { banner.gem, banner.clock.remaining, banner.radius, banner.clock.inside,
                banner.clock.inside ? 0.0 : banner.clock.linger };
        }
        return view;
    }
}
