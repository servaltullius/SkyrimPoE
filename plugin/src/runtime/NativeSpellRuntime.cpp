#include "PCH.h"
#include "runtime/NativeSpellRuntime.h"

#include "core/Gen1SpellDelivery.h"
#include "runtime/CombatHooks.h"
#include "runtime/FieldSpellRuntime.h"
#include "runtime/FormIds.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/TotemWorld.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <random>
#include <unordered_map>
#include <unordered_set>

namespace SkyrimPoE::Runtime
{
    namespace
    {
        struct PendingNativeRepeat
        {
            std::uint8_t slotIndex = 0;
            RE::FormID originCellFormId = 0;
            RE::SpellItem* spell = nullptr;
            Core::NativeSpellDescriptor desc{};
            Core::NativeSpellAugmentStats aug{};
            double remainingSec = 0.18;
            float basePower = 1.0f;   // 첫 시전의 엔진 발 power(이중 시전 등). 반복 발이 이어받는다.
            bool fixedAim = false;    // 메아리: 첫 시전의 조준 그대로
            bool sealRepeat = false;  // 촉발: 반복 피해 배율을 받음(결정 297, 메아리는 받지 않음)
            RE::NiPoint3 origin{};
            RE::NiPoint3 dir{};
            double powerMult = 1.0;   // 권능의 대가: 첫 시전이 권능을 소모했으면 반복도 그 배율을 받는다
            Core::NativeTempest tempest{};
        };

        Core::CommandQueue* g_queue = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;

        std::mutex g_nativeMutex;
        std::unordered_map<const RE::MagicItem*, BoundNativeSpellEntry> g_boundBySpell;
        // 주문의 마지막 시전이 권능 충전으로 얻은 피해 배율. 투사체 세기에 싣는 주문(NativeShotCarriesPower)은
        // 시전 때 그 발을 찾지 못한 경우에만, 다음 프레임에 실을 때까지 둔다. 나머지 주문은 다음 시전까지 둔다.
        // cast는 시전 번호다. 같은 주문의 새 시전은 항목을 덮어쓰거나 지우므로, 번호가 같으면 그 뒤에 새 시전이 없었다.
        struct PowerChargeMult
        {
            double mult = 1.0;
            std::uint64_t cast = 0;
        };
        std::unordered_map<const RE::MagicItem*, PowerChargeMult> g_powerChargeMult;
        std::uint64_t g_powerChargeCast = 0;
        std::atomic<std::uint64_t> g_powerCarriedAtCast{ 0 };  // 시전 때 바로 실은 횟수(시험이 갈래를 가른다)

        // 엔진이 막 쏜 이 시전의 발 세기에 권능 배율을 곱하고, 곱한 세기를 돌려준다. 찾지 못하면 없음.
        // 시전 훅은 발을 쏜 그 스레드에서 부른다(손 시전 훅은 여러 스레드에서 불림, 프로토타입 10 로그). 아직 한 번도 갱신되지 않은
        // 발만 고르므로 그 스레드가 방금 만든 발을 바꾼다(다른 스레드의 투사체 갱신과 겹치지 않는다는 것은 미확인).
        std::optional<float> CarryPowerToJustLaunchedShot(const RE::SpellItem* spell, double power)
        {
            const auto shot = ProjectileRuntime::FindRecentEngineSpellShot(
                spell, 1.0f, static_cast<float>(power), ProjectileRuntime::kJustLaunchedShotSec);
            if (!shot.found) return std::nullopt;
            g_powerCarriedAtCast.fetch_add(1, std::memory_order_relaxed);
            return shot.power;
        }

        // 광선은 MissileProjectile::ProcessImpacts를 통과하지 않는다. 즉발·단일 체력 번개 효과에 한해
        // 권능과 같은 방식으로 이 손이 막 쏜 광선에 실어도 번개 추가 피해와 같다. 결정 83에 따라
        // 매지카/지구력이나 화상 등 다른 효과의 세기까지 커질 수 있는 주문은 이 경로를 쓰지 않는다.
        bool PureShockBeam(const RE::SpellItem* spell, const Core::NativeSpellDescriptor& desc)
        {
            if (!spell || !desc.isLightning || desc.projectileKind != Core::NativeProjectileKind::Beam ||
                !Core::NativeShotCarriesPower(desc) || spell->effects.size() != 1) return false;
            const auto* effect = spell->effects[0];
            const auto* base = effect ? effect->baseEffect : nullptr;
            return base && !effect->effectItem.duration && base->IsDetrimental() &&
                base->data.archetype == RE::EffectArchetypes::ArchetypeID::kValueModifier &&
                base->data.primaryAV == RE::ActorValue::kHealth && base->data.resistVariable == RE::ActorValue::kResistShock &&
                !base->data.flags.any(RE::EffectSetting::EffectSettingData::Flag::kRecover);
        }

        void CarryBeamBonus(RE::MagicCaster* caster, RE::SpellItem* spell, const Core::NativeSpellDescriptor& desc,
            const Core::NativeTempest& bonus)
        {
            if (!bonus.binding || !PureShockBeam(spell, desc)) return;
            (void)ProjectileRuntime::FindRecentEngineSpellShot(spell, 1.0f,
                static_cast<float>(1.0 + bonus.lightningPct / 100.0), ProjectileRuntime::kJustLaunchedShotSec,
                ProjectileRuntime::NativeFork{ caster->GetCastingSource(), false });
        }
        // 파생 주문(망토의 연결 주문, 위험 지대의 주문) → 원래 연결 주문(P4b-3 F7)
        std::unordered_map<const RE::MagicItem*, const RE::MagicItem*> g_derivedToOriginal;
        std::array<std::optional<BoundNativeSpellEntry>, Core::kSkillSlotCount> g_boundBySlot;
        std::unordered_map<std::uint8_t, Core::Gen1SealState> g_nativeSeals;
        std::vector<PendingNativeRepeat> g_pendingRepeats;
        std::uint64_t g_lastSyncedSnapVersion = 0;

        thread_local bool g_inNativeAugmentLaunch = false;
        thread_local NativeSpellRuntime::HandCast* g_handCast{};

        struct ScopedNativeAugmentGuard
        {
            bool prev = false;
            ScopedNativeAugmentGuard() noexcept : prev(g_inNativeAugmentLaunch) { g_inNativeAugmentLaunch = true; }
            ~ScopedNativeAugmentGuard() noexcept { g_inNativeAugmentLaunch = prev; }
        };

        bool IsOwnProxySpell(const RE::SpellItem* spell) noexcept
        {
            if (!spell || spell == TotemWorld::Power()) return true;
            const auto* file = spell->GetFile(0);
            if (!file) return false;
            if (std::string_view(file->fileName) != FormIds::kPluginName) {
                return false;
            }
            const auto local = spell->GetFormID() & (file->IsLight() ? 0xFFFu : 0xFFFFFFu);
            for (const auto id : FormIds::kProxySpells) {
                if (id == local) return true;
            }
            for (const auto id : FormIds::kProxyPowers) {
                if (id == local) return true;
            }
            return false;
        }

        std::uint32_t ExtractLocalFormId(const RE::TESForm* form, const RE::TESFile* file) noexcept
        {
            if (!form || !file) return 0;
            return form->GetFormID() & (file->IsLight() ? 0xFFFu : 0xFFFFFFu);
        }

        std::string SchoolLabelKo(RE::ActorValue skill)
        {
            switch (skill) {
            case RE::ActorValue::kDestruction: return "파괴";
            case RE::ActorValue::kRestoration: return "회복";
            case RE::ActorValue::kConjuration: return "소환";
            case RE::ActorValue::kAlteration: return "변화";
            case RE::ActorValue::kIllusion: return "환영";
            default: return "마법";
            }
        }

        bool HasKeywordContaining(const RE::EffectSetting* mgef, std::string_view needle)
        {
            if (!mgef || !mgef->keywords || mgef->numKeywords == 0) {
                return false;
            }
            for (std::uint32_t i = 0; i < mgef->numKeywords; ++i) {
                const auto* kw = mgef->keywords[i];
                if (!kw) continue;
                const char* edid = kw->GetFormEditorID();
                if (edid && std::string_view(edid).find(needle) != std::string_view::npos) {
                    return true;
                }
            }
            return false;
        }

        Core::NativeSpellDescriptor BuildDescriptor(RE::SpellItem* spell)
        {
            Core::NativeSpellDescriptor desc{};
            if (!spell) return desc;
            const auto* file = spell->GetFile(0);
            if (!file) return desc;
            const auto localId = ExtractLocalFormId(spell, file);
            desc.bindingId = Core::FormatSpellBindingId(file->fileName, localId);
            const char* rawName = spell->GetName();
            desc.displayName = (rawName && rawName[0] != '\0') ? std::string(rawName) : desc.bindingId;

            if (const auto* costliest = spell->GetCostliestEffectItem(); costliest && costliest->baseEffect) {
                desc.schoolName = SchoolLabelKo(costliest->baseEffect->GetMagickSkill());
            } else {
                desc.schoolName = "마법";
            }

            desc.isRepeatable = (spell->GetCastingType() == RE::MagicSystem::CastingType::kFireAndForget);
            desc.baseChargeTime = spell->data.chargeTime;  // 폼은 바꾸지 않는다(빠른 시전은 ScaleChargeDelta)
            desc.baseCost = static_cast<double>(spell->data.costOverride);

            switch (spell->data.delivery) {
            case RE::MagicSystem::Delivery::kSelf: desc.delivery = Core::NativeDelivery::Self; break;
            case RE::MagicSystem::Delivery::kTouch: desc.delivery = Core::NativeDelivery::Touch; break;
            case RE::MagicSystem::Delivery::kAimed: desc.delivery = Core::NativeDelivery::Aimed; break;
            case RE::MagicSystem::Delivery::kTargetActor: desc.delivery = Core::NativeDelivery::TargetActor; break;
            case RE::MagicSystem::Delivery::kTargetLocation: desc.delivery = Core::NativeDelivery::TargetLocation; break;
            default: desc.delivery = Core::NativeDelivery::Unknown; break;
            }

            for (const auto* eff : spell->effects) {
                if (!eff || !eff->baseEffect) continue;
                const auto* mgef = eff->baseEffect;
                if (mgef->IsDetrimental()) {
                    desc.hasDamage = true;
                }
                if (mgef->GetArchetype() == RE::EffectSetting::Archetype::kCloak) {
                    desc.hasCloak = true;
                } else if (mgef->GetArchetype() == RE::EffectSetting::Archetype::kSpawnHazard) {
                    desc.hasHazard = true;
                }
                if (eff->effectItem.area > 0) {
                    desc.isArea = true;
                }
                if (const auto* proj = mgef->data.projectileBase) {
                    if (proj->data.explosionType != nullptr) {
                        desc.isArea = true;
                    }
                }
                switch (mgef->data.resistVariable) {
                case RE::ActorValue::kResistFire: desc.isFire = true; break;
                case RE::ActorValue::kResistFrost: desc.isCold = true; break;
                case RE::ActorValue::kResistShock: desc.isLightning = true; break;
                case RE::ActorValue::kPoisonResist:
                case RE::ActorValue::kResistDisease: desc.isChaos = true; break;
                default: break;
                }
                if (HasKeywordContaining(mgef, "MagicDamageFire")) desc.isFire = true;
                if (HasKeywordContaining(mgef, "MagicDamageFrost")) desc.isCold = true;
                if (HasKeywordContaining(mgef, "MagicDamageShock")) desc.isLightning = true;
            }
            // 검수: RE::Projectile::LaunchData(spell) 및 VTABLE_MissileProjectile 훅과 100% 일치하도록
            // 주 효과(GetAVEffect)의 projectileBase가 kMissile일 때만 투사체 주문으로 분류한다.
            if (const auto* avEff = spell->GetAVEffect()) {
                desc.powerAffectsMagnitude = avEff->data.flags.all(RE::EffectSetting::EffectSettingData::Flag::kPowerAffectsMagnitude);
                if (const auto* proj = avEff->data.projectileBase) {
                    using PT = RE::BGSProjectileData::Type;
                    const auto types = proj->data.types;
                    if (types.any(PT::kMissile)) {
                        desc.isProjectile = true;
                        desc.projectileKind = Core::NativeProjectileKind::Missile;
                    } else if (types.any(PT::kGrenade)) {
                        desc.projectileKind = Core::NativeProjectileKind::Lobber;
                    } else if (types.any(PT::kBeam)) {
                        desc.projectileKind = Core::NativeProjectileKind::Beam;
                    } else if (types.any(PT::kFlamethrower)) {
                        desc.projectileKind = Core::NativeProjectileKind::Flame;
                    } else if (types.any(PT::kCone)) {
                        desc.projectileKind = Core::NativeProjectileKind::Cone;
                    } else if (types.any(PT::kBarrier)) {
                        desc.projectileKind = Core::NativeProjectileKind::Barrier;
                    } else if (types.any(PT::kArrow)) {
                        desc.projectileKind = Core::NativeProjectileKind::Arrow;
                    }
                }
            }
            return desc;
        }

        // 원래 주문이 효과로 거는 파생 주문을 모은다. 망토는 효과의 연결 폼, 위험 지대는 HAZD의 주문이다(houseCARL로 확인).
        void CollectDerivedSpells(const RE::SpellItem* spell, std::vector<const RE::MagicItem*>& out)
        {
            if (!spell) return;
            for (const auto* eff : spell->effects) {
                const auto* mgef = eff ? eff->baseEffect : nullptr;
                if (!mgef || !mgef->data.associatedForm) continue;
                if (mgef->GetArchetype() == RE::EffectSetting::Archetype::kCloak) {
                    if (const auto* derived = mgef->data.associatedForm->As<RE::MagicItem>()) {
                        out.push_back(derived);
                    }
                } else if (mgef->GetArchetype() == RE::EffectSetting::Archetype::kSpawnHazard) {
                    if (const auto* hazard = mgef->data.associatedForm->As<RE::BGSHazard>(); hazard && hazard->data.spell) {
                        out.push_back(hazard->data.spell);
                    }
                }
            }
        }

        RE::SpellItem* ResolveSpellFromBindingId(std::string_view bindingId)
        {
            const auto parsed = Core::ParseSpellBindingId(bindingId);
            if (!parsed) return nullptr;
            auto* handler = RE::TESDataHandler::GetSingleton();
            return handler ? handler->LookupForm<RE::SpellItem>(parsed->localFormId, parsed->pluginName) : nullptr;
        }

        float ReadDualCastEffectiveness()
        {
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* val = settings ? settings->GetSetting("fMagicDualCastingEffectivenessBase") : nullptr;
            const float v = (val && val->GetType() == RE::Setting::Type::kFloat) ? val->GetFloat() : 1.0f;
            return (std::isfinite(v) && v > 0.0f) ? v : 1.0f;
        }

        double ReadDualCastMult(bool dualCast)
        {
            if (!dualCast) return 1.0;
            auto* settings = RE::GameSettingCollection::GetSingleton();
            const auto* val = settings ? settings->GetSetting("fMagicDualCastingCostMult") : nullptr;
            return (val && val->GetType() == RE::Setting::Type::kFloat) ? val->GetFloat() : 1.0;
        }

        void ExecuteNativeRepeatVolley(const PendingNativeRepeat& rep)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || player->IsDead() || !player->Is3DLoaded() || !rep.spell) {
                return;
            }
            const auto* actorState = player->AsActorState();
            if (!actorState || player->IsInKillMove() || player->IsInRagdollState() || actorState->IsStaggered() ||
                actorState->IsSwimming() || actorState->IsBleedingOut()) {
                return;
            }
            if (const auto* controls = RE::ControlMap::GetSingleton();
                controls && !controls->IsFightingControlsEnabled()) {
                return;
            }
            const RE::FormID currentCellId = player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0;
            if (rep.originCellFormId != 0 && currentCellId != rep.originCellFormId) {
                return;
            }
            const auto boundNow = NativeSpellRuntime::FindBoundSlot(rep.slotIndex);
            if (!boundNow || boundNow->spell != rep.spell || !boundNow->aug.valid) {
                return;
            }

            RE::NiPoint3 origin = rep.origin;
            RE::NiPoint3 dir = rep.dir;
            if (!rep.fixedAim) {
                ProjectileRuntime::ComputePlayerAim(player, origin, dir);
            }

            ScopedNativeAugmentGuard guard;
            if (rep.desc.isProjectile) {
                const std::uint8_t totalCount = static_cast<std::uint8_t>(
                    std::clamp<int>(1 + static_cast<int>(rep.aug.additionalProjectiles), 1, 13));
                ProjectileRuntime::LaunchNativeSpellVolley(
                    rep.spell, rep.aug, origin, dir, totalCount, false, rep.sealRepeat, rep.basePower, false,
                    FieldSpellRuntime::ValidNative(rep.tempest, boundNow->gemInstanceId) ? rep.tempest : Core::NativeTempest{});
                if (auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand)) {
                    caster->PlayReleaseSound(rep.spell);
                }
            } else if (auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand)) {
                // 투사체가 아닌 주문의 촉발 반복 배율은 effectiveness로 보낸다. 이 경로가 크기에 곱해지는지는 게임에서 확인하지 못함(결정 297, 미확인).
                const float effectiveness = static_cast<float>(
                    Core::NativeShotDamageScale(rep.aug, false, false, rep.sealRepeat));
                caster->CastSpellImmediate(rep.spell, false, nullptr, effectiveness, false, 0.0f, player);
                caster->PlayReleaseSound(rep.spell);
                // 권능을 소모한 시전의 반복이면 반복이 쏜 발에도 싣는다. 첫 시전의 배율은 이미 그 시전의 발로 옮겨 지웠다.
                // 즉시 시전은 발을 그 자리에서 쏘므로(광선 시험, 룬 메아리 시험 P3cPowerRuneEcho) 막 쏜 발이 없으면 쏜 것이 없다고 보고 싣지 않는다.
                // 다음 프레임까지 기다리면 이미 실은 첫 시전의 발을 다시 골라 두 번 곱할 수 있다(2026-12-05 검수).
                if (rep.powerMult != 1.0 && Core::NativeShotCarriesPower(rep.desc)) {
                    (void)CarryPowerToJustLaunchedShot(rep.spell, rep.powerMult);
                }
                if (FieldSpellRuntime::ValidNative(rep.tempest, boundNow->gemInstanceId))
                    CarryBeamBonus(caster, rep.spell, rep.desc, rep.tempest);
            }
        }
    }

    void NativeSpellRuntime::Initialize(
        Core::CommandQueue* queue,
        Core::StatEngine* statEngine,
        const Core::DataPack* dataPack,
        const Core::Config* config)
    {
        g_queue = queue;
        g_statEngine = statEngine;
        g_dataPack = dataPack;
        g_config = config;
    }

    std::vector<Core::NativeSpellDescriptor> NativeSpellRuntime::EnumeratePlayerNativeSpells(RE::PlayerCharacter* player)
    {
        std::vector<Core::NativeSpellDescriptor> out;
        if (!player) return out;

        std::unordered_set<RE::FormID> seen;
        const auto consider = [&](RE::SpellItem* spell) {
            if (!spell || !seen.insert(spell->GetFormID()).second) return;
            if (spell->GetSpellType() != RE::MagicSystem::SpellType::kSpell) return;
            if (spell->effects.empty() || IsOwnProxySpell(spell)) return;
            if (!spell->GetFile(0)) return;
            const char* nm = spell->GetName();
            if (!nm || nm[0] == '\0') return;
            auto desc = BuildDescriptor(spell);
            if (!desc.bindingId.empty()) {
                out.push_back(std::move(desc));
            }
        };

        if (const auto* base = player->GetActorBase(); base && base->actorEffects) {
            for (std::uint32_t i = 0; i < base->actorEffects->numSpells; ++i) {
                consider(base->actorEffects->spells ? base->actorEffects->spells[i] : nullptr);
            }
        }
        for (auto* sp : player->GetActorRuntimeData().addedSpells) {
            consider(sp);
        }

        // 공격/투사체 주문이 위로 오도록 정렬(투사체+피해 우선, 그 다음 이름순)
        std::sort(out.begin(), out.end(), [](const auto& a, const auto& b) {
            const int sa = (a.isProjectile ? 4 : 0) + (a.hasDamage ? 2 : 0) + (a.isArea ? 1 : 0);
            const int sb = (b.isProjectile ? 4 : 0) + (b.hasDamage ? 2 : 0) + (b.isArea ? 1 : 0);
            if (sa != sb) return sa > sb;
            return a.displayName < b.displayName;
        });
        return out;
    }

    std::optional<Core::NativeSpellDescriptor> NativeSpellRuntime::DescribeBindingId(std::string_view bindingId)
    {
        auto* spell = ResolveSpellFromBindingId(bindingId);
        if (!spell) return std::nullopt;
        auto desc = BuildDescriptor(spell);
        return desc.bindingId.empty() ? std::nullopt : std::optional{ std::move(desc) };
    }

    RE::SpellItem* NativeSpellRuntime::ResolveBindingSpell(std::string_view bindingId)
    {
        return ResolveSpellFromBindingId(bindingId);
    }

    Core::NativeSpellDescriptor NativeSpellRuntime::DescribeSpell(RE::SpellItem* spell)
    {
        return BuildDescriptor(spell);
    }

    std::vector<const RE::MagicItem*> NativeSpellRuntime::DerivedSpellsOf(const RE::SpellItem* spell)
    {
        std::vector<const RE::MagicItem*> out;
        CollectDerivedSpells(spell, out);
        return out;
    }

    bool NativeSpellRuntime::CanPlayerBindNativeSpell(RE::PlayerCharacter* player, std::string_view bindingId)
    {
        if (!player) return false;
        auto* spell = ResolveSpellFromBindingId(bindingId);
        if (!spell || spell->GetSpellType() != RE::MagicSystem::SpellType::kSpell || IsOwnProxySpell(spell)) {
            return false;
        }
        return player->HasSpell(spell);
    }

    void NativeSpellRuntime::SyncBoundSpells()
    {
        if (MapDeviceRuntime::IsUninstallCleanupActive() || !g_dataPack || !g_config) {
            return;
        }
        const auto st = SaveLoad::GetStateCopy();
        const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const auto gemGen = SaveLoad::WorldGemGeneration();

        std::unordered_map<const RE::MagicItem*, BoundNativeSpellEntry> nextBySpell;
        std::array<std::optional<BoundNativeSpellEntry>, Core::kSkillSlotCount> nextBySlot{};

        if (gemGen >= 1) {
            for (std::uint8_t i = 0; i < Core::kSkillSlotCount; ++i) {
                const auto& slot = st.slots[i];
                if (!slot.occupied || !Core::IsNativeSpellId(slot.gem.gemId)) {
                    continue;
                }
                auto* spell = ResolveSpellFromBindingId(slot.gem.gemId);
                if (!spell) {
                    continue;
                }
                auto desc = BuildDescriptor(spell);
                auto aug = Core::ComputeNativeSpellAugment(
                    slot, desc, *g_dataPack, snap.get(), g_config->enforceGemRequirements, gemGen);
                // Q3=A: 원본 주문의 시전 방식을 유지한다. 빠른 시전은 공유 주문 폼의 chargeTime을 바꾸지 않고(같은 주문을 쓰는
                // NPC까지 빨라짐, 2026-11-30 검수), 플레이어 시전자가 충전 중일 때만 ScaleChargeDelta로 충전 시간 증분을 키운다.
                BoundNativeSpellEntry entry{ i, spell, std::move(desc), std::move(aug), slot.gem.instanceId };
                nextBySpell[spell] = entry;
                nextBySlot[i] = std::move(entry);
            }
        }

        std::unordered_map<const RE::MagicItem*, const RE::MagicItem*> nextDerived;
        std::vector<const RE::MagicItem*> derived;
        for (const auto& [spellPtr, entry] : nextBySpell) {
            derived.clear();
            CollectDerivedSpells(entry.spell, derived);
            for (const auto* d : derived) {
                // 파생 주문이 따로 스킬 칸에 연결돼 있으면 그 연결이 먼저다.
                if (d && !nextBySpell.contains(d)) {
                    nextDerived.emplace(d, spellPtr);
                }
            }
        }

        std::scoped_lock lk(g_nativeMutex);
        // 봉인은 젬별이다(결정 287). 멈춘 화면에서 주문을 바꾸거나 촉발을 뺐다 끼우면 진행 틱이 지울 틈이 없어 여기서 지운다.
        for (std::uint8_t i = 0; i < Core::kSkillSlotCount; ++i) {
            const auto& before = g_boundBySlot[i];
            const auto& after = nextBySlot[i];
            if (!before || !after || before->spell != after->spell || before->gemInstanceId != after->gemInstanceId ||
                !after->aug.valid || !after->aug.isSealedSkill)
                g_nativeSeals.erase(i);
        }
        g_boundBySpell = std::move(nextBySpell);
        g_derivedToOriginal = std::move(nextDerived);
        g_boundBySlot = std::move(nextBySlot);
    }

    std::optional<BoundNativeSpellEntry> NativeSpellRuntime::FindBoundSpell(const RE::MagicItem* spell)
    {
        if (!spell) return std::nullopt;
        std::scoped_lock lk(g_nativeMutex);
        const auto it = g_boundBySpell.find(spell);
        return (it != g_boundBySpell.end()) ? std::optional{ it->second } : std::nullopt;
    }

    std::optional<BoundNativeSpellEntry> NativeSpellRuntime::FindBoundSpellForDamage(const RE::MagicItem* spell)
    {
        if (!spell) return std::nullopt;
        std::scoped_lock lk(g_nativeMutex);
        const auto derived = g_derivedToOriginal.find(spell);
        const auto it = g_boundBySpell.find(derived != g_derivedToOriginal.end() && !g_boundBySpell.contains(spell) ? derived->second : spell);
        if (it == g_boundBySpell.end()) return std::nullopt;
        auto entry = it->second;
        if (const auto power = g_powerChargeMult.find(entry.spell); power != g_powerChargeMult.end()) entry.aug.damageMult *= power->second.mult;
        return entry;
    }

    std::optional<BoundNativeSpellEntry> NativeSpellRuntime::FindBoundSlot(std::uint8_t slotIndex)
    {
        if (slotIndex >= Core::kSkillSlotCount) return std::nullopt;
        std::scoped_lock lk(g_nativeMutex);
        return g_boundBySlot[slotIndex];
    }

    bool NativeSpellRuntime::OnNativeCheckCast(
        RE::MagicCaster* caster,
        RE::MagicItem* spell,
        bool dualCast,
        RE::MagicSystem::CannotCastReason* reason)
    {
        if (g_inNativeAugmentLaunch || !caster || !spell) {
            return true;
        }
        const auto bound = FindBoundSpell(spell);
        const double costMult = bound && bound->aug.valid ? bound->aug.manaCostMult : 1.0;
        // 기본 비용은 엔진이 확인했다. 엔진은 예약해 둔 매지카를 모르므로 예약이 있으면 연결하지 않은 주문도 다시 본다.
        if (costMult == 1.0 && !CombatHooks::HasReservedMagicka()) {
            return true;
        }
        if (!bound && spell->GetSpellType() != RE::MagicSystem::SpellType::kSpell) {
            return true;
        }
        // 검수: 집중형(Concentration) 주문은 초당 연속 소모라 시전 시 일회성 차액/선행 차단 기준이 맞지 않으므로 건너뛴다.
        if (spell->GetCastingType() == RE::MagicSystem::CastingType::kConcentration) {
            return true;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        auto* av = player ? player->AsActorValueOwner() : nullptr;
        if (!player || !av) {
            return true;
        }
        const double baseCost = static_cast<double>(spell->CalculateMagickaCost(player)) * ReadDualCastMult(dualCast);
        const double totalCost = baseCost * costMult;
        if (CombatHooks::SpendableMagicka(*av) + 0.01 < totalCost) {
            if (reason) {
                *reason = RE::MagicSystem::CannotCastReason::kMagicka;
            }
            return false;
        }
        return true;
    }

    NativeSpellRuntime::HandCast::HandCast(RE::MagicCaster* caster, RE::MagicItem* spell, bool dualCast,
        std::uint64_t generation) : previous(g_handCast)
    {
        // ActorMagicCaster::SpellCast 원본이 동기 적중을 낼 수도 있다. 중첩 호출은 앞선 문맥을 가린다.
        g_handCast = this;
        if (!caster || !spell || g_inNativeAugmentLaunch || !g_queue || g_queue->CurrentGeneration() != generation ||
            MapDeviceRuntime::IsUninstallCleanupActive() ||
            caster->currentSpell != spell || spell->GetSpellType() != RE::MagicSystem::SpellType::kSpell ||
            spell->GetCastingType() != RE::MagicSystem::CastingType::kFireAndForget) return;
        auto* player = RE::PlayerCharacter::GetSingleton();
        using Source = RE::MagicSystem::CastingSource;
        if (!player || player->IsDead() || RE::PlayerCharacter::IsGodMode() ||
            (caster != player->GetMagicCaster(Source::kLeftHand) && caster != player->GetMagicCaster(Source::kRightHand))) return;
        const auto bound = FindBoundSpell(spell);
        if (!bound || !bound->aug.valid || !bound->gemInstanceId || !bound->spell) return;
        // vtable 09는 ActorMagicCaster에만 설치된다. 비용을 건너뛴 즉시 시전은 제외한다.
        const auto* actorCaster = static_cast<RE::ActorMagicCaster*>(caster);
        if (actorCaster->flags.any(RE::ActorMagicCaster::Flags::kSkipCheckCast) ||
            !(caster->currentSpellCost > 0 || actorCaster->costCharged > 0)) return;
        const auto mana = Core::NativeFieldCast::PaidMana(bound->aug.valid, !g_inNativeAugmentLaunch,
            bound->desc.isRepeatable, spell->CalculateMagickaCost(player), ReadDualCastMult(dualCast), bound->aug.manaCostMult);
        if (!(mana > 0)) return;
        hand = caster;
        item = spell;
        captured = FieldSpellRuntime::CaptureNative(generation, bound->gemInstanceId, mana, bound->desc.isLightning);
    }

    NativeSpellRuntime::HandCast::~HandCast()
    {
        g_handCast = previous;
    }

    bool NativeSpellRuntime::EmpowerDirectHit(Core::DamagePacket& base, const BoundNativeSpellEntry& bound,
        const RE::MagicItem* spell, RE::MagicSystem::CastingSource source, const Core::NativeTempest& missile)
    {
        if (spell != bound.spell || !bound.aug.valid) return false;
        if (bound.desc.isProjectile) {
            if (!FieldSpellRuntime::ValidNative(missile, bound.gemInstanceId)) return false;
            Core::AddTempestLightning(base, missile.lightningPct);
            return true;
        }
        const auto cast = g_handCast;
        if (!cast || cast->released || !cast->hand || cast->item != spell || cast->captured.consumed ||
            source != cast->hand->GetCastingSource() || g_inNativeAugmentLaunch ||
            !FieldSpellRuntime::ValidNative(cast->captured.bonus, bound.gemInstanceId)) return false;
        cast->synchronous = true;
        Core::AddTempestLightning(base, cast->captured.bonus.lightningPct);
        return true;
    }

    void NativeSpellRuntime::OnNativeSpellCast(
        RE::MagicCaster* caster,
        RE::MagicItem* spell,
        bool dualCast)
    {
        if (g_inNativeAugmentLaunch || !caster || !spell || !g_queue) {
            return;
        }
        const auto bound = FindBoundSpell(spell);
        if (!bound || !bound->aug.valid || !bound->spell) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || player->IsDead()) {
            return;
        }

        // 권능의 대가는 이번 시전에만 붙는다. 미사일·룬 같은 투척형·광선은 이 시전이 쏜 엔진 발의 세기에 싣고, 추가 발·반복 발이
        // 그 세기를 이어받는다. 실제 시전에서는 엔진이 발을 쏜 뒤 여기 오므로 바로 싣고, 그 발을 찾지 못하면 아래 작업이
        // 다음 프레임에 실을 때까지 주문에 배율을 걸어 둔다. 망토·위험 지대·자기 중심 주문 등은 다음 시전까지 주문에 건다.
        const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const double power = stats && spell->GetCastingType() != RE::MagicSystem::CastingType::kConcentration ?
            PassiveRuntime::ConsumePowerForSpell(*stats, PassiveRuntime::SpellSource::Native) : 1.0;
        const bool shotPower = power != 1.0 && Core::NativeShotCarriesPower(bound->desc);
        const auto carriedPower = shotPower ? CarryPowerToJustLaunchedShot(bound->spell, power) : std::nullopt;
        const bool carried = carriedPower.has_value();
        std::uint64_t powerCast = 0;
        {
            std::scoped_lock lk(g_nativeMutex);
            if (power != 1.0 && !carried) g_powerChargeMult[bound->spell] = { power, powerCast = ++g_powerChargeCast };
            else g_powerChargeMult.erase(bound->spell);
        }

        RE::NiPoint3 origin{};
        RE::NiPoint3 dir{};
        ProjectileRuntime::ComputePlayerAim(player, origin, dir);
        const RE::FormID originCellId = player->GetParentCell() ? player->GetParentCell()->GetFormID() : 0;

        std::uint32_t sealRepeats = 0;
        if (bound->aug.isSealedSkill) {
            std::scoped_lock lk(g_nativeMutex);
            if (const auto it = g_nativeSeals.find(bound->slotIndex); it != g_nativeSeals.end()) {
                sealRepeats = Core::Gen1SealRepeatCount(it->second.BreakAll(), bound->aug.repeatsPerBrokenSeal);
            }
        }

        // 보조 마나 배율 추가 차액만 DLL이 청구(원본 주문 BaseCost 미변경; 집중형은 초당 소모 불일치 방지로 제외).
        // 시전한 순간에 예약한다. 다음 갱신에서 빠지기 전에 맞아도 같은 매지카로 피해를 대신 받지 않는다.
        if (bound->aug.manaCostMult > 1.0 && spell->GetCastingType() != RE::MagicSystem::CastingType::kConcentration) {
            const double baseCost = static_cast<double>(spell->CalculateMagickaCost(player)) * ReadDualCastMult(dualCast);
            CombatHooks::ReserveMagicka(baseCost * (bound->aug.manaCostMult - 1.0));
        }

        const auto gen = g_queue->CurrentGeneration();
        auto entry = *bound;
        // 엔진 기본 비용과 위에서 예약한 차액을 다시 지불하지 않는다. 시전 1회만 보주·유지비에 통지한다.
        const auto tempest = g_handCast && g_handCast->released && g_handCast->hand == caster && g_handCast->item == spell ?
            FieldSpellRuntime::CommitNative(g_handCast->captured, entry.gemInstanceId, origin) : Core::NativeTempest{};
        const auto& nodes = stats ? stats->passiveAilments.weaponNodes : Core::WeaponPassives{};
        const auto roll = [] {
            thread_local std::mt19937 rng{std::random_device{}()};
            return std::uniform_real_distribution<double>(0.0, 100.0)(rng);
        };
        // The descriptor's fire-and-forget spells are both Cascadable and Repeatable.
        const bool handCast = entry.desc.isRepeatable &&
            (caster == player->GetMagicCaster(RE::MagicSystem::CastingSource::kLeftHand) ||
             caster == player->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand));
        const auto extra = nodes.RollRepeats(handCast, handCast, roll);
        if (entry.desc.isProjectile && !entry.aug.forkEnabled && nodes.forkChancePct > 0)
            entry.aug.forkEnabled = roll() < nodes.forkChancePct;
        if (tempest.binding && g_handCast && !g_handCast->synchronous)
            CarryBeamBonus(caster, entry.spell, entry.desc, tempest);
        if (entry.desc.isProjectile && (nodes.forkChancePct > 0 || tempest.binding))
            (void)ProjectileRuntime::FindRecentEngineSpellShot(entry.spell, 1.0f, 1.0f,
                ProjectileRuntime::kJustLaunchedShotSec,
                ProjectileRuntime::NativeFork{caster->GetCastingSource(), entry.aug.forkEnabled, tempest});
        g_queue->EnqueueForGeneration(gen, [entry, dualCast, origin, dir, originCellId, sealRepeats, extra, power, shotPower, carriedPower, powerCast, tempest]() {
            if (MapDeviceRuntime::IsUninstallCleanupActive()) return;
            auto* pl = RE::PlayerCharacter::GetSingleton();
            if (!pl || pl->IsDead() || !entry.spell) return;

            // 검수(2026-11-30): 추가 발·반복 발도 엔진 0번 발과 같은 기본 power(이중 시전이면 그 배율)를 받는다.
            // 0번 발을 찾지 못하면(이미 부딪혀 사라짐 등) 이중 시전 효과 GMST로 대신한다.
            // 권능: 시전 때 실었으면 그 발의 세기에 이미 배율이 들어 있다(그 발이 사라졌으면 시전 때 구한 세기를 쓴다).
            // 못 실었으면 여기서 곱하되, 그 사이 같은 주문의 새 시전이 있었으면 고를 발이 새 시전의 것일 수 있어 곱하지 않는다.
            bool pending = false;
            if (shotPower && powerCast != 0) {
                std::scoped_lock lk(g_nativeMutex);
                const auto it = g_powerChargeMult.find(entry.spell);
                pending = it != g_powerChargeMult.end() && it->second.cast == powerCast;
            }
            const float pendingPower = pending ? static_cast<float>(power) : 1.0f;
            float basePower = 1.0f;
            if (entry.desc.isProjectile) {
                const float fallback = carriedPower ? *carriedPower : dualCast ? ReadDualCastEffectiveness() : 1.0f;
                basePower = ProjectileRuntime::FindRecentEngineSpellShot(entry.spell, fallback, pendingPower).power;
            } else if (pending) {
                (void)ProjectileRuntime::FindRecentEngineSpellShot(entry.spell, 1.0f, pendingPower);
            }
            if (pending) {
                // 배율을 투사체 세기로 옮겼으니(이미 맞았으면 그 적중이 받았으니) 주문에 건 배율은 지운다.
                std::scoped_lock lk(g_nativeMutex);
                if (const auto it = g_powerChargeMult.find(entry.spell); it != g_powerChargeMult.end() && it->second.cast == powerCast)
                    g_powerChargeMult.erase(it);
            }

            // 1) 다중 투사체(Multishot): 원본 0번 발은 엔진이 이미 쐈으므로 추가분(additionalProjectiles)만 부채꼴 복제 발사
            if (entry.desc.isProjectile && entry.aug.additionalProjectiles > 0) {
                ScopedNativeAugmentGuard guard;
                ProjectileRuntime::LaunchNativeSpellVolley(
                    entry.spell, entry.aug, origin, dir, entry.aug.additionalProjectiles, true, false, basePower, false, tempest);
            }

            // 2) 주문 메아리(Spell Echo) + 촉발(Unleash) 지연 반복 예약
            const auto steps = Core::PlanGen1Repeats(static_cast<std::uint8_t>(entry.aug.echoCascades + extra.echo),
                sealRepeats + extra.repeat);
            if (!steps.empty()) {
                std::scoped_lock lk(g_nativeMutex);
                for (const auto& step : steps) {
                    if (g_pendingRepeats.size() >= 16) break;
                    g_pendingRepeats.push_back(PendingNativeRepeat{
                        entry.slotIndex,
                        originCellId,
                        entry.spell,
                        entry.desc,
                        entry.aug,
                        step.delaySec,
                        basePower,
                        step.kind == Core::Gen1RepeatKind::Echo,
                        step.kind == Core::Gen1RepeatKind::Seal && !(extra.repeat && &step == &steps.back()),
                        origin,
                        dir,
                        shotPower ? power : 1.0,
                        tempest
                    });
                }
            }
        });
    }

    void NativeSpellRuntime::Tick(double deltaSec, bool gamePaused)
    {
        if (gamePaused || !std::isfinite(deltaSec) || deltaSec <= 0.0) {
            return;
        }
        if (g_statEngine) {
            if (const auto snap = g_statEngine->GetSnapshot(); snap && snap->version != g_lastSyncedSnapVersion) {
                g_lastSyncedSnapVersion = snap->version;
                SyncBoundSpells();
            }
        }

        std::vector<PendingNativeRepeat> due;
        {
            std::scoped_lock lk(g_nativeMutex);
            // Unleash 봉인 충전
            for (std::uint8_t i = 0; i < Core::kSkillSlotCount; ++i) {
                const auto& opt = g_boundBySlot[i];
                if (opt && opt->aug.valid && opt->aug.isSealedSkill && opt->aug.maxSeals > 0) {
                    g_nativeSeals[i].Advance(deltaSec, opt->aug.sealGainIntervalSec, opt->aug.maxSeals);
                } else {
                    g_nativeSeals.erase(i);
                }
            }
            for (auto it = g_pendingRepeats.begin(); it != g_pendingRepeats.end();) {
                it->remainingSec -= deltaSec;
                if (it->remainingSec <= 0.0) {
                    due.push_back(std::move(*it));
                    it = g_pendingRepeats.erase(it);
                } else {
                    ++it;
                }
            }
        }

        for (const auto& rep : due) {
            ExecuteNativeRepeatVolley(rep);
        }
    }

    void NativeSpellRuntime::ResetOnRevert()
    {
        std::scoped_lock lk(g_nativeMutex);
        g_boundBySpell.clear();
        g_powerChargeMult.clear();
        g_derivedToOriginal.clear();
        for (auto& slot : g_boundBySlot) {
            slot.reset();
        }
        g_nativeSeals.clear();
        g_pendingRepeats.clear();
        g_lastSyncedSnapVersion = 0;
    }

    std::uint64_t NativeSpellRuntime::PowerCarriedAtCastCountForTest() noexcept
    {
        return g_powerCarriedAtCast.load(std::memory_order_relaxed);
    }

    float NativeSpellRuntime::ScaleChargeDelta(RE::MagicCaster* caster, float delta)
    {
        if (!caster || !std::isfinite(delta) || delta <= 0.0f || MapDeviceRuntime::IsUninstallCleanupActive()) {
            return delta;
        }
        if (caster->state.get() != RE::MagicCaster::State::kCharging || !caster->currentSpell) {
            return delta;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || caster->GetCasterAsActor() != player) {
            return delta;
        }
        const auto bound = FindBoundSpell(caster->currentSpell);
        if (!bound || !bound->aug.valid) {
            return delta;
        }
        // 결정 410: 연결한 원본 주문은 패시브의 시전 속도도 충전 시간에 받는다.
        const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
        const double mult = Core::NativeCastSpeedMult(bound->aug, stats.get(), Core::NativeSpellElement(bound->desc));
        if (!std::isfinite(mult) || std::abs(mult - 1.0) < 0.001) {
            return delta;
        }
        static std::atomic<std::uint32_t> logCount{ 0 };
        if (logCount.fetch_add(1, std::memory_order_relaxed) < 10) {
            SKSE::log::info("NativeSpellRuntime: charging {:08X} with cast speed x{:.3f} (timer {:.3f}, form chargeTime {:.3f}).",
                caster->currentSpell->GetFormID(), mult, caster->castingTimer,
                bound->spell ? bound->spell->data.chargeTime : 0.0f);
        }
        return delta * static_cast<float>(mult);
    }

    bool NativeSpellRuntime::IsInNativeAugmentLaunch() noexcept
    {
        return g_inNativeAugmentLaunch;
    }
}
