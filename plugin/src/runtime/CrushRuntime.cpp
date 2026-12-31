#include "PCH.h"
#include "runtime/BodyBend.h"
#include "runtime/CrushRuntime.h"

#include "core/Config.h"
#include "core/CrushSkills.h"
#include "core/DamageConversion.h"
#include "core/GemForms.h"
#include "core/Gen1SpellDelivery.h"
#include "core/NativeBinding.h"
#include "core/PowerSkills.h"
#include "core/SkillSystem.h"
#include "core/BuffShow.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BladePillarRuntime.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FieldScene.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ModelEffects.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SkillCues.h"
#include "runtime/SoundEffects.h"
#include "runtime/RallyRuntime.h"
#include "runtime/SpiritRuntime.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SkillMotion.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <numbers>
#include <random>
#include <utility>
#include <vector>

namespace SkyrimPoE::Runtime::CrushRuntime
{
    namespace
    {
        namespace Crush = Core::CrushSkills;
        using Kind = Crush::Kind;
        using Player = RE::PlayerCharacter;
        using Actor = RE::Actor;
        using Point = RE::NiPoint3;
        using ID = RE::FormID;
        using Epoch = std::uint64_t;
        using Stats = Core::StatSnapshot;
        using Hand = Core::AttackHand;
        using Cue = Core::SoundCue;
        using Owner = ModelEffects::Owner;
        constexpr float kScale = static_cast<float>(Core::kPoe2ToSkyrimDistanceScale);
        constexpr float kLeapRange = 60 * kScale;
        constexpr Point kChest{ 0, 0, 55 };
        constexpr std::size_t kQueueLimit = 48;

        const Core::DataPack* g_pack{};
        const Core::Config* g_config{};
        Core::StatEngine* g_engine{};
        Core::SkillSystem* g_skills{};
        std::atomic<std::uint32_t> g_thread{};

        struct Hands
        {
            Core::WeaponClassification main{}, off{};
            ID weapon{}, second{}, shield{};
            std::array<Core::InventoryItemKey, 2> keys{};
            bool operator==(const Hands&) const = default;
            bool Dual() const { return second && Crush::Mace(off); }

            bool Requirements(const Stats& stats, Kind kind) const
            {
                // An inactive shield does not invalidate a main-hand-only slam.
                return (kind == Kind::MagmaBarrier || !stats.gearSlotReqFailed[0]) &&
                    (!(Dual() || Crush::IsShield(kind)) || !stats.gearSlotReqFailed[1]);
            }
        };

        struct Cast
        {
            std::shared_ptr<const Stats> stats;
            std::uint8_t slot{};
            Hands hands;
            Crush::Skill data;
            Crush::ContactArea contact;
            Crush::Ancestral ancestor;
            Core::WarcryEmpowerment bonus;
            Crush::SlamSupports augment;
            double speed{}, rate{}, areaMod{ 1 }, duration{ 1 }, cooldown{};
            bool left{};
            const Core::ComputedSkillStats& Skill() const { return stats->slotStats[slot]; }
            Epoch Gem() const { return Skill().gemInstanceId; }
            double Radius(bool secondary = false) const
            {
                const auto base = secondary ? data.secondaryRadius : data.radius;
                return (Crush::IsSlam(data.kind) ? Core::PobCalcRadius(base, areaMod) : base * std::sqrt(areaMod)) * kScale;
            }
            double AftershockArea() const { return Skill().AftershockAreaMod(ancestor.boosted); }
            void SetSlamArea(double mod, Point from, Point& to)
            {
                if (data.kind == Kind::Sunder) {
                    const auto previous = data.WaveReach(areaMod);
                    if (previous > 0) to = from + (to - from) * static_cast<float>(data.WaveReach(mod) / previous);
                }
                areaMod = mod;
            }
        };
        using Source = std::shared_ptr<const Cast>;
        enum class Effect { Attack, Shock, Burst, Return, Fissure, Echo, DirectStrike, Splash };
        struct Job
        {
            Source source;
            Point from{}, to{};
            double due{}, start{};
            RE::ActorHandle target;
            Epoch visual{};
            Point grip{};     // 던지는 망치의 머리가 마지막으로 손에 있던 자리
            double lean{};    // 그때 자루가 나아갈 쪽으로 기운 각도
            float yaw{};      // 돌아오는 망치가 박혀 있던 방향
            bool returning{}, repeat{}, directAim{}, directional{}, airborne{};  // airborne은 뛰어오른 몸이나 뽑힌 망치
            unsigned step{}, echoes{};
            Crush::Wave wave;
        };
        struct Pillar { Source source; Point at; double until{}; Epoch visual{}; float yaw{}; };
        struct Signal { Point at; double radius{}; bool cry{}; };

        // Only the game thread touches a session's contents. Reset can detach one
        // from any thread. A reentrant hit or load cannot destroy an in-flight cast.
        struct Session
        {
            FieldScene scene;
            double now{}, busy{};
            Epoch serial{}, flying{};
            bool left{};
            std::vector<Job> jobs;
            std::vector<Pillar> pillars;
            std::vector<Signal> signals;
            Crush::Hammer hammer;
            Pillar lodged;
            std::vector<Crush::Trace> fissures;
            std::vector<Source> owners;
            Crush::Imbuement lava;
            Source magma, spray, channel;
            Point sprayAt{}, sprayFacing{};
            double nextPulse{}, raiseBy{};
            bool blocking{}, drumming{};  // 방패를 들었는가, 다음에 두드릴 무기를 들어 올리는 중인가
            double bareUntil{};           // 망치를 던진 손이 비어 보이는 동안
            bool lavaFull{};  // 마그마가 다 찬 순간을 한 번만 알린다
        };
        std::atomic<std::shared_ptr<Session>> g_session;
        std::atomic<unsigned> g_waveSteps{}, g_shieldPulses{};  // 시험이 읽는다
        RE::NiPointer<RE::NiAVObject> g_bared;                  // 던진 망치 대신 보이지 않게 한 손의 무기. 주 갱신에서만 쓴다

        // 던지기 전에 손에 쥔 망치. 주 갱신에서만 쓴다.
        struct InHand
        {
            Epoch visual{};
            bool held{};
            Point way{}, grip{};
            double lean{};
        };
        InHand g_inHand;

        bool MainThread() { return g_thread.load() == REX::W32::GetCurrentThreadId(); }

        std::shared_ptr<Session> Live()
        {
            if (!MainThread() || !g_engine || !g_pack || !g_config || !g_skills || !ModState::AllowsGameplay()) return {};
            const auto session = g_session.load();
            return session && FieldScene::Current() == session->scene ? session : nullptr;
        }

        Hands Held(Player* player)
        {
            Hands held;
            held.keys = EquipmentSync::GetCurrentHandKeys();
            held.main = EquipmentSync::ClassifyHeldWeapon(player, false, &held.weapon);
            if (Core::IsTwoHanded(held.main.kind)) return held;
            held.off = EquipmentSync::ClassifyHeldWeapon(player, true, &held.second);
            auto* form = player->GetEquippedObject(true);
            const auto* armour = form ? form->As<RE::TESObjectARMO>() : nullptr;
            if (armour && EquipmentSync::ClassifyArmorEquipSlot(armour) == Core::EquipSlot::OffHand)
                held.shield = armour->GetFormID();
            return held;
        }

        // landing은 뛰었다가 막 내려선 때다. 옮겨진 몸은 잠깐 떠 있는 것으로 나온다.
        bool CanMove(Player* player, bool shield, bool landing = false)
        {
            const auto* controls = RE::ControlMap::GetSingleton();
            const auto* state = player->AsActorState();
            return controls && controls->IsFightingControlsEnabled() && controls->IsMovementControlsEnabled() &&
                state && state->IsWeaponDrawn() && state->GetSitSleepState() == RE::SIT_SLEEP_STATE::kNormal &&
                !state->IsSwimming() && !state->IsBleedingOut() && !state->IsStaggered() &&
                state->GetKnockState() == RE::KNOCK_STATE_ENUM::kNormal && (shield || !player->IsBlocking()) &&
                !player->IsOnMount() && (landing || SkillMotion::Gliding() || !player->IsInMidair()) && !player->IsInKillMove() &&
                !player->IsInRagdollState() && !player->IsStaggering() && !CycloneRuntime::IsActive();
        }

        bool Usable(const Core::ComputedSkillStats& skill)
        {
            return skill.gemInstanceId && (!g_config->enforceGemRequirements || skill.requirementMet) &&
                Core::GemForms::AllowsExecution(1, skill.gemId) && (skill.gemId != "gem.MagmaBarrier" || skill.auraActive);
        }

        bool Current(const Session& s, const Cast& c)
        {
            if (Live().get() != &s) return false;
            const auto stats = g_engine->GetSnapshot();
            if (!stats || stats->gemGeneration != 1) return false;
            const auto& skill = stats->slotStats[c.slot];
            return skill.gemInstanceId == c.Gem() && skill.gemId == c.Skill().gemId && Usable(skill) &&
                c.hands.Requirements(*stats, c.data.kind) &&
                c.hands == Held(Player::GetSingleton()) &&
                Crush::Compatible(c.data.kind, c.hands.main, c.hands.off, c.hands.shield != 0, stats->localShieldArmour);
        }

        std::shared_ptr<Cast> Prepare(std::uint8_t index, const Stats& stats)
        {
            const auto snap = g_engine->GetSnapshot();
            if (!snap || snap.get() != &stats || stats.gemGeneration != 1 || index >= stats.slotStats.size()) return {};
            const auto& skill = stats.slotStats[index];
            if (!Usable(skill)) return {};
            const auto saved = SaveLoad::GetStateCopy();
            const auto& link = saved.slots[index];
            if (!link.occupied || link.gem.instanceId != skill.gemInstanceId || link.gem.gemId != skill.gemId) return {};
            const auto* def = g_pack->FindGem(skill.gemId, 1, stats.SkillQuality(link.gem.quality));
            const auto data = def ? Crush::Skill::Read(*def, skill.level) : std::nullopt;
            if (!data) return {};
            auto cast = std::make_shared<Cast>();
            cast->hands = Held(Player::GetSingleton());
            const auto& held = cast->hands;
            if (!Crush::Compatible(data->kind, held.main, held.off, held.shield != 0, stats.localShieldArmour)) return {};
            const auto gear = EquipmentSync::GetCurrentGearSnapshot();
            if ((held.weapon && gear[0].baseFormId != held.weapon && data->kind != Kind::MagmaBarrier) ||
                (held.Dual() && gear[1].baseFormId != held.second) ||
                (held.shield && gear[1].baseFormId != held.shield)) return {};
            cast->stats = snap;
            cast->data = *data;
            cast->slot = index;
            cast->areaMod = skill.areaOfEffectMod;
            cast->duration = stats.skillDurationMultiplier * skill.supportDamage.durationMult;
            cast->rate = gear[0].baseWeaponAttackRate;
            if (held.Dual()) cast->rate = (cast->rate + gear[1].baseWeaponAttackRate) / 2;
            // The generation-1 equipment curve already includes local speed in
            // its weapon rate. The shield's fixed period must also exclude it.
            const auto local = [&](std::size_t hand) {
                return std::max(0.1, 1 + gear[hand].stats.localIncAttackSpeedPct / 100);
            };
            const double speed = held.Dual() ? (local(0) + local(1)) / 2 : local(0);
            cast->speed = Crush::IsShield(data->kind) ? skill.attackSpeedMult : skill.attackSpeedMult / speed;
            const double recovery = 1 + (stats.passiveAilments.cooldownRecoveryIncPct +
                skill.supportDamage.cooldownRecoveryIncPct + data->recoveryIncrease) / 100;
            if (data->kind == Kind::ForgeHammer)
                cast->cooldown = def->GetCalculationRow(skill.level)->cooldown / std::max(0.1, recovery);
            if (data->kind == Kind::MagmaBarrier) {
                cast->speed = std::max(0.1, recovery);
                cast->areaMod = stats.AttackAreaMultiplier(0);
            }
            cast->augment = Crush::SlamSupports::Read(link, *g_pack, g_config->enforceGemRequirements ? &stats : nullptr);
            if (!(cast->areaMod > 0 && data->Time(cast->rate, cast->speed) > 0)) return {};
            if (!held.Requirements(stats, data->kind)) return {};
            return cast;
        }

        bool Clear(Player* player, Point from, Point to)
        {
            const auto delta = to - from;
            const float distance = delta.Length();
            return player->GetParentCell() && player->GetParentCell()->GetbhkWorld() && std::isfinite(distance) &&
                (distance <= 1 || ProjectileRuntime::WallDistance(player, from, delta / distance, distance) >= distance);
        }

        Point Facing(Player* player)
        {
            const auto yaw = player->GetAngleZ();
            return { std::sin(yaw), std::cos(yaw), 0 };
        }

        std::optional<Point> Ground(Player* player, Point from, Point next)
        {
            next.z = ProjectileRuntime::GroundZ(player, next);
            if (!(std::abs(next.z - from.z) <= 64) || !Clear(player, from + kChest, next + kChest)) return {};
            return next;
        }

        // 땅속으로 가는 물결의 한 걸음. 떨어진 무기나 꽂힌 화살은 지나간다.
        std::optional<Point> Creep(Player* player, Point from, Point next)
        {
            next.z = ProjectileRuntime::GroundZ(player, next);
            const auto wall = ProjectileRuntime::WallBetween(player, from + kChest, next + kChest);
            if (std::abs(next.z - from.z) <= 64 && wall.empty()) return next;
            SKSE::log::info("CrushRuntime: 물결이 멈춤(높이 차 {:.0f}, {}).", next.z - from.z, wall.empty() ? "벽 없음" : wall);
            return {};
        }

        // 땅을 타고 나아가 닿은 자리. 비탈은 오르내리고 벽이나 낭떠러지 앞에서 멈춘다. 한 걸음에 다 재면 완만한 비탈도 벽으로 본다.
        Point Follow(Player* player, Point from, Point to)
        {
            constexpr float kStride = 45.0f;
            const Point way{ to.x - from.x, to.y - from.y, 0 };
            const auto strides = std::max(1, static_cast<int>(std::ceil(way.Length() / kStride)));
            for (int i = 0; i < strides; ++i) {
                const auto next = Creep(player, from, from + way / static_cast<float>(strides));
                if (!next) break;
                from = *next;
            }
            return from;
        }

        std::optional<Point> Landing(Player* player, Point from, Point to)
        {
            const Point delta{ to.x - from.x, to.y - from.y, 0 };
            const float travel = delta.Length();
            const float height = std::max(140.0f, player->GetHeight() + 8.0f);
            if (!(travel >= 68 && travel <= kLeapRange + 1 && height <= 240)) return {};
            const auto dir = delta / travel;
            const Point side{ -dir.y, dir.x, 0 };
            const auto steps = static_cast<unsigned>(std::ceil(travel / 32));
            float prev = from.z;
            for (unsigned i = 1; i <= steps; ++i) {
                auto sample = from + delta * (static_cast<float>(i) / static_cast<float>(steps));
                sample.z = prev;  // 바닥은 바로 앞 자리의 높이에서 찾는다. 처음 높이에서 찾으면 긴 비탈을 놓친다
                const float z = ProjectileRuntime::GroundZ(player, sample);
                if (!Crush::LeapSample(prev, z)) return {};
                prev = z;
            }
            Point landing{ to.x, to.y, prev + 2 };
            if (!ProjectileRuntime::CanLand(player, landing)) return {};
            for (float width : { -30.0f, 0.0f, 30.0f }) {
                const auto shoulder = side * width;
                for (float h : { 12.0f, 65.0f, height }) {
                    const auto offset = shoulder + Point{ 0, 0, h };
                    if (!Clear(player, from + offset, landing + offset)) return {};
                }
                const auto foot = landing + shoulder + Point{ 0, 0, 6 };
                if (!Clear(player, foot, foot + Point{ 0, 0, height })) return {};
            }
            return landing;
        }

        double Roll()
        {
            static thread_local std::mt19937 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0, 1)(rng);
        }

        void Push(Actor* target, Point origin)
        {
            if (target->IsDead() || target->IsDeleted() || target->IsDisabled() || !target->Is3DLoaded() ||
                target->IsInKillMove() || target->IsInRagdollState() || SkillExecution::IsBossOrDragon(target)) return;
            auto* process = target->GetActorRuntimeData().currentProcess;
            if (!process) return;
            const auto delta = target->GetPosition() - origin;
            if (delta.x * delta.x + delta.y * delta.y < 25.0f) origin.y -= 20.0f;
            process->KnockExplosion(target, origin, static_cast<float>(Core::kGen1KnockbackBaseMagnitude));
        }

        // The hammer changes its conversion on the secondary stat set. The shield
        // substitutes the shield's local defence for the main weapon, even if a
        // stronger weapon is in the other hand. Feed both into the passive path once.
        NativeHitDamage SpecialHit(const Cast& c, Actor* target, Effect effect, Hand hand,
            const Core::TargetCriticalBonus& critical, const Core::PassiveFlags& life)
        {
            const auto& stats = *c.stats;
            const auto& data = c.data;
            const auto& skill = c.Skill();
            const bool shield = Crush::IsShield(data.kind);
            Core::DamagePacket raw;
            if (shield) {
                const auto type = data.kind == Kind::MagmaBarrier ? Core::DamageType::Fire : Core::DamageType::Physical;
                raw.byType[static_cast<std::size_t>(type)] = data.shield.Damage(stats.localShieldArmour, stats.localShieldEvasion);
                for (std::size_t i = 0; i < raw.byType.size(); ++i) {
                    raw.byType[i].min += stats.addedAttackDamage[i];
                    raw.byType[i].max += stats.addedAttackDamage[i];
                }
            } else {
                raw = stats.grantedAttackBase;
                Crush::ConvertFire(raw, effect == Effect::Fissure || effect == Effect::Echo ? data.fissureFire : data.fire);
            }
            Core::NativeHitKind kind{ .attack = true, .melee = true, .area = true,
                .channelling = data.kind == Kind::ResonatingShield, .triggered = data.kind == Kind::MagmaBarrier,
                .offHand = hand == Hand::Off, .supportDamage = skill.supportDamage, .warcry = c.bonus,
                .shieldAttack = shield, .physicalMore = skill.swordPhysicalMult };
            c.ancestor.ApplySpecial(raw, kind.supportDamage, stats.passiveAilments.weaponNodes);
            return ResolveNativeHit(target, raw, stats, kind, false, !shield, skill.dealNoElemental,
                skill.dealNoChaos, critical, &life);
        }

        bool Eligible(const Session& s, Actor* target, bool direct)
        {
            if (!direct) return s.scene.Eligible(target);
            if (!SkillExecution::CanDamageTarget(Player::GetSingleton(), target, true) ||
                FieldScene::World(target) != s.scene.world) return false;
            const auto run = MapDeviceRuntime::GetMapActorScaling(target->GetFormID()).runId;
            return !run || run == s.scene.run;
        }

        bool Hit(const Session& s, const Cast& c, Actor* target, Effect effect, Hand hand, double factor)
        {
            if (!Current(s, c) || !Eligible(s, target, effect == Effect::DirectStrike)) return false;
            const auto& data = c.data;
            const auto& skill = c.Skill();
            const auto& stats = *c.stats;
            const auto generation = s.scene.generation;
            const auto id = target->GetFormID();
            auto& breaks = Core::ActiveEnemyArmourBreaks();
            const bool payoff = data.kind == Kind::LeapSlam && breaks.IsFullyBroken(id, generation);
            const bool shield = Crush::IsShield(data.kind);
            const bool spray = data.kind == Kind::MagmaBarrier;
            const auto forced = CombatHooks::GetTestCritOverride();
            const auto chance = skill.EffectiveCritChancePct();
            const bool critical = forced == 1 || (forced < 0 && !stats.resoluteTechnique &&
                !skill.cannotCrit && Roll() * 100 < chance);
            const auto crit = critical ? skill.targetCritical : Core::TargetCriticalBonus{};
            const auto life = PassiveRuntime::TargetLife(target, true);
            const double metres = Player::GetSingleton()->GetPosition().GetDistance(target->GetPosition()) / (10 * kScale);
            NativeHitDamage hit;
            if (shield || data.kind == Kind::ForgeHammer) {
                hit = SpecialHit(c, target, effect, hand, crit, life);
                factor *= data.attack * skill.swordHitMult * stats.AttackDamageFactor(metres);
            } else {
                auto [damage, conditions, gain] = skill.AttackDamage(c.ancestor.boosted, c.ancestor.avatarFire);
                gain.Apply(c.bonus, damage, conditions, skill.dealNoElemental, skill.dealNoChaos);
                hit.hit = std::move(damage);
                if (Core::HasRandomElementExtra(hit.hit) || Core::HasRandomElementExtra(conditions.basis)) {
                    const auto chosen = static_cast<std::size_t>(Roll() * 3);
                    hit.hit = Core::ResolveRandomElementExtra(hit.hit, chosen);
                    conditions.basis = Core::ResolveRandomElementExtra(conditions.basis, chosen);
                }
                (void)ResolveTargetAilmentHit(target, hit.hit, conditions, hit.ailments, crit, &life);
                hit.openingLife = Core::IsOpening(life) ? conditions.openingLife : 0;
                skill.supportDamage.ApplyCloseCombat(metres, hit.hit, hit.ailments);
                const auto normal = stats.AccuracyDamageFactor();
                if (normal > 0) factor *= stats.AccuracyDamageFactor(metres * data.accuracyPenalty) / normal;
            }
            if (payoff) factor *= 1 + data.payOffDamage / 100;
            if (critical) factor *= std::max(1.0, skill.critMultiplierPct / 100);
            for (std::size_t i = 0; i < hit.hit.byType.size(); ++i) {
                const auto roll = forced >= 0 ? 0.5 : Roll();
                for (auto* packet : { &hit.hit, &hit.ailments }) {
                    auto& range = packet->byType[i];
                    const double value = std::max(0.0, std::lerp(range.min, range.max, roll)) * factor;
                    range = { value, value };
                }
            }
            const auto& damage = hit.hit;
            const double poe = damage.TotalAverage();
            const double amount = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
            if (!(poe > 0 && amount > 0 && std::isfinite(amount))) return false;
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            const auto type = static_cast<Core::DamageType>(strongest - damage.byType.begin());
            const auto* pen = skill.elementalPenetration ? &skill.penetrationPct : nullptr;
            double dealt{}, physical{};
            const bool direct = effect == Effect::DirectStrike ||
                (!spray && effect == Effect::Attack && data.kind != Kind::ArmourBreaker);
            const bool react = direct || (data.kind == Kind::ArmourBreaker && effect == Effect::Attack);
            // 던진 망치의 폭발과 멀리 나아간 물결은 손에 든 무기가 닿은 것이 아니다. 무기의 마법 부여나 쳐내기가 따라붙지 않게 한다.
            constexpr double kHeldReach = 2.0;  // 200유닛
            const bool held = react && !shield && data.kind != Kind::ForgeHammer &&
                (data.kind == Kind::ArmourBreaker || metres <= kHeldReach);
            if (!SkillExecution::DealDirectSkillDamage(target, amount, type, direct, false, false,
                    Core::PhysicalDamageFraction(damage), &damage, pen, &stats, react, &dealt,
                    held ? SkillExecution::Blow(hand == Hand::Off) : SkillExecution::Origin::SecondaryAttack,
                    std::nullopt, &physical) ||
                generation != CombatHooks::CombatGeneration() || g_session.load().get() != &s) return false;
            const bool sundered = data.kind == Kind::Sunder && breaks.TrySunder(id, generation, 100, 0, c.duration);
            if (payoff || sundered) SkillCues::Shatter(*target);
            if (!shield) RallyRuntime::OnMeleeHit(target, c.bonus, data.kind == Kind::ArmourBreaker);
            Core::SkillAilmentModifiers mods;
            mods.hand = hand;
            mods.offHandMace = !shield;
            mods.rageMeleeHit = true;
            mods.rageSupport = skill.supportDamage.rageMeleeHit;
            mods.twoHandMelee = !shield && stats.twoHandMelee;
            mods.poisonChancePct = skill.supportPoisonChancePct;
            mods.heavyStunCharges = skill.supportHeavyStunCharges;
            mods.cannotPoison = skill.dealNoChaos;
            mods.damageDealtPoe = dealt * poe / amount;
            mods.stunBuildupMorePct = data.StunBonus(payoff && breaks.ConsumeFullyBroken(id, generation));
            mods.cannotBreakArmour = data.kind == Kind::Sunder || data.kind == Kind::LeapSlam;
            mods.skillArmourBreakIncPct = data.breakIncrease;
            mods.weaponArmourBreak = data.armourBreak;
            if (!shield) {
                const auto& local = stats.weaponLocal[static_cast<std::size_t>(hand)];
                mods.weaponSunderChancePct = local.sunderChancePct;
                mods.weaponArmourBreak += local.flatArmourBreak;
            }
            PassiveRuntime::RecordHit({ target, critical, true, &stats, generation, hit.openingLife });
            PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, generation);
            PassiveRuntime::RecordAttackRecovery(stats, hand, physical * poe / amount, generation);
            (void)AilmentRuntime::ApplyPlayerHitAilments(target, hit.ailments, critical,
                AilmentRuntime::HitKind::Attack, skill.igniteChancePct, stats.starforgeShock, 0, 0, 0,
                false, 0, mods, pen, !spray, life, generation);
            if (critical) {
                if (Core::HasElementalHitDamage(damage)) CombatHooks::NotifyPlayerElementalCrit();
                if (!spray) MetaRuntime::ReportCrit(target, poe, false);
            }
            return true;
        }

        bool Strike(const Session& s, const Cast& c, Actor* actor, Point center, Effect effect, double factor)
        {
            const auto& data = c.data;
            const bool paired = c.hands.Dual() && Crush::IsSlam(data.kind);
            factor *= c.ancestor.damage * (paired ? data.dualDamage : 1.0);
            if (effect == Effect::Return) factor *= data.recall / data.attack;
            else if (effect != Effect::Attack) factor *= data.secondary / data.attack;
            if (effect == Effect::Echo) factor *= data.aftershock;
            const auto hand = Crush::IsShield(data.kind) || c.left ? Hand::Off : Hand::Main;
            const bool first = Hit(s, c, actor, effect, hand, factor);
            const bool other = paired && Hit(s, c, actor, effect, Hand::Off, factor);
            if (!first && !other) return false;
            if (data.kind == Kind::LeapSlam) Push(actor, center);
            return true;
        }

        template<class F>
        void Area(const Session& s, const Cast& c, Point center, double radius, F visit)
        {
            if (!(radius > 0) || !Current(s, c)) return;
            for (const auto& actor : s.scene.Collect(center, radius)) {
                if (!s.scene.Eligible(actor.get()) || !Clear(Player::GetSingleton(), center + kChest,
                    ProjectileGeometry::ActorAimCenter(actor.get()))) continue;
                visit(actor.get());
            }
        }

        // 땅을 부수지 않고 퍼지기만 하는 충격파
        void ShockWave(Point at, double radius)
        {
            ModelEffects::Play(ModelEffects::kShockRing, at, static_cast<float>(radius / ModelEffects::kModelRadius), Core::kShockRingSec);
        }

        // 흙과 돌이 솟는 충격. way가 있으면 그쪽으로 돌려 놓는다.
        void BreakGround(Point at, double radius, Point way = {})
        {
            ModelEffects::Play(ModelEffects::kEarthBurst, at, static_cast<float>(radius / ModelEffects::kModelRadius), Core::kEarthBurstSec, way);
        }

        void ArmourStrike(const Session& s, const Cast& c, Actor* actor, bool directAim)
        {
            auto* player = Player::GetSingleton();
            const auto origin = player->GetPosition();
            const auto center = actor->GetPosition();
            const auto primary = actor->GetFormID();
            const auto hand = c.left ? Hand::Off : Hand::Main;
            const auto impact = directAim ? Effect::DirectStrike : Effect::Attack;
            const double splash = c.contact.splashRadius * kScale;
            ModelEffects::Play(ModelEffects::kBreakerHit, ModelEffects::BodyCenter(*actor), actor->GetScale(),
                Core::kBreakerHitSec, center - origin);
            if (splash > 0) ShockWave(center, splash);
            SoundEffects::Play(Cue::IronNova, center);
            // A blocked blow still shakes the ground around it, and the spirits strike on their own.
            bool struck = Hit(s, c, actor, impact, hand, 1);
            if (!Current(s, c)) return;
            std::vector<RE::ActorHandle> touched;
            Area(s, c, center, splash, [&](Actor* victim) {
                if (victim->GetFormID() != primary && Hit(s, c, victim, Effect::Splash, hand, c.contact.splashMult))
                    touched.push_back(victim->GetHandle());
            });

            // Echo the whole strike twice, including its original splash, before
            // one knockback. No target or hand may start another spirit or use.
            for (unsigned i = 0; i < c.ancestor.echoes && Current(s, c); ++i) {
                const auto facing = Facing(player);
                const float side = i ? 34.0f : -34.0f;
                const auto from = origin + Point{ facing.y * side, -facing.x * side, 0 };
                const auto spirit = (Clear(player, origin + kChest, from + kChest) ? from : origin) + Point{ 0, 0, 66 };
                ModelEffects::Play(ModelEffects::kEchoSlash, spirit,
                    static_cast<float>(c.contact.reach * kScale / ModelEffects::kModelRadius), Core::kEchoSlashSec, facing);
                if (!i) SoundEffects::Play(Cue::EchoStrike, origin);
                constexpr auto factor = Crush::Ancestral::kEchoDamage;
                struck |= Hit(s, c, actor, impact, hand, factor);
                for (const auto& handle : touched)
                    if (const auto target = handle.get())
                        (void)Hit(s, c, target.get(), Effect::Splash, hand, factor * c.contact.splashMult);
            }
            if (!Current(s, c)) return;
            if (struck) Push(actor, origin);
            for (const auto& handle : touched)
                if (const auto target = handle.get()) Push(target.get(), center);
        }

        void Pulse(const Session& s, const Cast& c, Point at, Effect effect, double factor = 1)
        {
            const auto radius = c.Radius(effect == Effect::Burst);
            Area(s, c, at, radius, [&](Actor* actor) { Strike(s, c, actor, at, effect, factor); });
        }

        void Flame(Point at, double radius)
        {
            ModelEffects::Play(ModelEffects::kSnapFire, at, static_cast<float>(radius / ModelEffects::kModelRadius), 0.45f);
            ModelEffects::Play(ModelEffects::kFireEmbers, at, static_cast<float>(radius / 160), 0.75f);
        }

        Crush::Node Node(Point p) { return { p.x, p.y, p.z }; }
        Point Position(Crush::Node p) { return { static_cast<float>(p.x), static_cast<float>(p.y), static_cast<float>(p.z) }; }

        void SignalSlam(Session& s, Point at, double radius, Actor* contact)
        {
            if (contact) BladePillarRuntime::OnSlam(contact, radius);
            if (!s.fissures.empty() && s.signals.size() < kQueueLimit) s.signals.push_back({ at, radius });
        }

        void Cooldown(const Session& s, const Cast& c)
        {
            if (s.scene.generation == CombatHooks::CombatGeneration() && &s == g_session.load().get())
                g_skills->StartCooldown(c.Gem(), c.cooldown);
        }

        constexpr float kHammerHead = 12.0f;  // 모형의 원점에서 머리 한가운데까지
        constexpr float kHammerGrip = 58.0f;  // 머리 한가운데에서 쥔 자리까지

        // 머리 한가운데를 at에 두고 자루를 way 쪽으로 lean만큼 눕힌다. 머리의 두 끝은 way의 앞뒤를 본다.
        void ShowHammer(Epoch visual, Point at, Point way, double lean)
        {
            const double along = std::sin(lean);
            const Core::FloorNormal up{ way.x * along, way.y * along, std::cos(lean) };
            const Point haft{ static_cast<float>(up.x), static_cast<float>(up.y), static_cast<float>(up.z) };
            ModelEffects::Hold(Owner::Crush, visual, ModelEffects::kForgeHammer, at - haft * kHammerHead, 1, std::atan2(way.y, way.x), up);
        }

        Point HammerWay(const Job& job)
        {
            const Point way{ job.to.x - job.from.x, job.to.y - job.from.y, 0 };
            const auto length = way.Length();
            return length > 1 ? way / length : Facing(Player::GetSingleton());
        }

        // 던지기 전에는 손에 쥔 망치가 팔을 따라 움직인다. 3인칭의 몸이 없으면 머리 위에서 떠난다.
        void PoseHammer()
        {
            auto& job = g_inHand;
            const auto way = job.way;
            auto* player = Player::GetSingleton();
            const auto* camera = RE::PlayerCamera::GetSingleton();
            auto* root = camera && !camera->IsInFirstPerson() ? player->Get3D(false) : nullptr;
            const auto* hand = root ? root->GetObjectByName("WEAPON") : nullptr;
            if (!hand) {
                job.grip = player->GetPosition() + Point{ 0, 0, 125 };
                job.lean = -std::numbers::pi / 2;
                return;
            }
            const auto blade = hand->world.rotate * Point{ 0, 1, 0 };
            job.grip = hand->world.translate + blade * kHammerGrip;
            job.lean = std::atan2(-blade.Dot(way), -blade.z);  // 자루 끝은 무기가 뻗은 반대쪽이다
            const Core::FloorNormal up{ -blade.x, -blade.y, -blade.z };
            // 자루가 옆으로 누우면 옆을 기준으로 삼을 수 없다.
            const bool sideways = std::abs(blade.x * -way.y + blade.y * way.x) > 0.95f;
            const float yaw = sideways ? std::atan2(-way.x, way.y) : std::atan2(way.y, way.x);
            ModelEffects::Hold(Owner::Crush, job.visual, ModelEffects::kForgeHammer, job.grip + blade * kHammerHead, 1, yaw, up);
        }

        // 주 갱신은 동작보다 먼저라 이때의 손은 앞 장의 자리다. 빠르게 휘두르면 망치가 손에서 떨어져 보이므로, 그리기 직전에
        // 이번 장의 손에 다시 맞춘다. 감춘 무기도 그때 다시 감춘다. 주 갱신에서만 감추면 그대로 그려졌다(2027-01-01 녹화).
        void FollowHand()
        {
            const bool live = g_session.load() != nullptr;  // 불러오는 동안과 안전 제거 뒤에는 회차가 비어 있다
            if (g_inHand.held && live) PoseHammer();
            if (!g_bared) return;
            g_bared->SetAppCulled(live);
            if (!live) g_bared.reset();
        }

        constexpr float kHammerLift = 10.0f;  // 돌아오기 전에 뽑혀 올라오는 높이

        // 부르는 동안 박힌 자리에서 떨며 뽑히고, 머리를 날아갈 쪽으로 돌린다. 머리의 앞뒤는 같은 모양이라 가까운 쪽으로 돈다.
        void StirHammer(const Job& job, double left)
        {
            const double part = std::clamp(1.0 - left / 0.35, 0.0, 1.0);
            const auto way = HammerWay(job);
            const double turn = std::remainder(std::atan2(way.y, way.x) - job.yaw, std::numbers::pi);
            const double yaw = job.yaw + turn * part * part;
            const Point facing{ static_cast<float>(std::cos(yaw)), static_cast<float>(std::sin(yaw)), 0 };
            const Point at = job.from + Point{ 0, 0, kHammerHead + kHammerLift * static_cast<float>(part * part) };
            ShowHammer(job.visual, at, facing, 0.09 * part * std::sin(left * 60.0));
        }

        // 앞으로 구르며 날아가 머리부터 박힌다. 돌아올 때는 뽑혀 구르다가 자루가 손을 향한다.
        void FlyHammer(const Job& job, double part)
        {
            const auto way = HammerWay(job);
            const auto share = static_cast<float>(part);
            const Point lodged{ 0, 0, kHammerHead + (job.returning ? kHammerLift : 0) }, caught{ 0, 0, 95 };
            const Point arc{ 0, 0, 160 * share * (1 - share) };
            constexpr double kTurn = 2 * std::numbers::pi;
            if (job.returning) {
                const auto from = job.from + lodged, to = job.to + caught;
                ShowHammer(job.visual, from + (to - from) * share + arc, way, part * (kTurn + kTurn / 4));
            } else {
                const auto to = job.to + lodged;
                ShowHammer(job.visual, job.grip + (to - job.grip) * share + arc, way, std::lerp(job.lean, kTurn, part));
            }
        }

        // 던진 동안 손에 남은 철퇴를 감춘다. 무기를 바꾸거나 불러오면 새 모형이 보이므로 감춘 것만 되돌리면 된다.
        void BareHand(bool bare)
        {
            if (bare == static_cast<bool>(g_bared)) return;
            if (!bare) {
                g_bared->SetAppCulled(false);
                g_bared.reset();
                return;
            }
            auto* root = Player::GetSingleton()->Get3D(false);
            if (auto* hand = root ? root->GetObjectByName("WEAPON") : nullptr) {
                g_bared.reset(hand);
                hand->SetAppCulled(true);
            }
        }

        void EndUnrecalledHammer(const Session& s)
        {
            if (s.lodged.source) return Cooldown(s, *s.lodged.source);
            if (!s.flying) return;
            // A scene change can discard the throw before Advance sees it.
            // A recalled hammer has already earned its reset, even in flight.
            for (const auto& job : s.jobs) {
                if (!job.returning && !job.repeat && job.source->Gem() == s.flying)
                    return Cooldown(s, *job.source);
            }
        }

        void RemoveTrace(Session& s, std::size_t index)
        {
            s.fissures.erase(s.fissures.begin() + index);
            s.owners.erase(s.owners.begin() + index);
        }

        // Use one hit per enemy across adjacent samples of the same spiral,
        // including the common origin. A separate slam can trigger it again.
        void BurnTrace(const Session& s, std::size_t index, Crush::Wave& wave, Effect effect)
        {
            const auto& trace = s.fissures[index];
            const auto& c = *s.owners[index];
            const double radius = effect == Effect::Echo ?
                Core::PobCalcRadius(c.data.secondaryRadius, c.AftershockArea()) * kScale : trace.radius;
            for (const auto& node : trace.path) {
                const auto at = Position(node);
                ModelEffects::Play(ModelEffects::kFireEmbers, at, 0.52f, 0.9f);
                Area(s, c, at, radius, [&](Actor* actor) {
                    if (wave.Touch(actor->GetFormID())) Strike(s, c, actor, at, effect, 1);
                });
            }
        }

        void Spiral(Session& s, const Pillar& hammer)
        {
            const auto& c = *hammer.source;
            const auto& data = c.data;
            // 함성이 박힌 망치를 부쉈다. 쇳조각과 땅이 함께 터지고 불길이 나선으로 번진다.
            BreakGround(hammer.at, c.Radius());
            Flame(hammer.at, c.Radius());
            SoundEffects::Play(Cue::ArmourBreak, hammer.at);
            SoundEffects::Play(Cue::ForgeSlam, hammer.at);
            Crush::Wave wave;
            for (unsigned i = 0; i < data.count; ++i) {
                Crush::Trace trace;
                trace.radius = c.Radius(true);
                trace.ready = s.now + 0.5;
                trace.until = s.now + data.fissureDuration * c.duration;
                Point point = hammer.at;
                const float angle = 2 * std::numbers::pi_v<float> * static_cast<float>(i) / static_cast<float>(data.count);
                for (unsigned j = 1; j <= 7; ++j) {
                    const auto heading = ProjectileGeometry::RotateYaw({ 0, 1, 0 }, angle + static_cast<float>(j) * 0.19f);
                    const auto ground = Ground(Player::GetSingleton(), point, point + heading * (6 * kScale));
                    if (!ground) break;
                    point = *ground;
                    trace.path.push_back(Node(point));
                }
                if (trace.path.empty()) continue;
                while (s.fissures.size() >= data.limit) RemoveTrace(s, 0);
                s.fissures.push_back(std::move(trace));
                s.owners.push_back(hammer.source);
                BurnTrace(s, s.fissures.size() - 1, wave, Effect::Fissure);
            }
        }

        void ProcessSignals(Session& s)
        {
            std::vector<Signal> signals;
            signals.swap(s.signals);
            for (const auto& signal : signals) {
                if (signal.cry) {
                    const auto inCryRange = [&](Point at) {
                        return signal.at.GetDistance(at) <= signal.radius &&
                            Clear(Player::GetSingleton(), signal.at + kChest, at + kChest);
                    };
                    const auto count = static_cast<unsigned>(s.pillars.size());
                    for (std::size_t i = s.pillars.size(); i-- > 0;) {
                        if (!inCryRange(s.pillars[i].at)) continue;
                        const auto pillar = s.pillars[i];
                        s.pillars.erase(s.pillars.begin() + i);
                        ModelEffects::Drop(Owner::Crush, pillar.visual);
                        BreakGround(pillar.at, 70.0);
                        SoundEffects::Play(Cue::GroundBreak, pillar.at);
                        Pulse(s, *pillar.source, pillar.at, Effect::Burst, pillar.source->data.SpikeMultiplier(count));
                    }
                    if (s.hammer.gem && inCryRange(s.lodged.at) &&
                        s.hammer.Finish(s.now, false, true) == Crush::HammerEnd::Shatter) {
                        const auto hammer = s.lodged;
                        s.lodged = {};
                        ModelEffects::Drop(Owner::Crush, hammer.visual);
                        Cooldown(s, *hammer.source);
                        Spiral(s, hammer);
                    }
                } else {
                    Crush::Wave wave;
                    for (const auto index : Crush::Propagate(s.fissures, Node(signal.at), signal.radius, s.now))
                        BurnTrace(s, index, wave, Effect::Echo);
                }
            }
        }

        void UpdateGround(Session& s)
        {
            std::erase_if(s.pillars, [&](const auto& pillar) {
                if (pillar.until > s.now && Current(s, *pillar.source)) {
                    ModelEffects::Hold(Owner::Crush, pillar.visual, ModelEffects::kEarthenPillar, pillar.at, 1);
                    return false;
                }
                ModelEffects::Drop(Owner::Crush, pillar.visual);
                return true;
            });
            if (s.hammer.gem) {
                if (s.hammer.Finish(s.now, false, false) == Crush::HammerEnd::Expire || !Current(s, *s.lodged.source)) {
                    Cooldown(s, *s.lodged.source);
                    ModelEffects::Drop(Owner::Crush, s.lodged.visual);
                    s.lodged = {};
                    s.hammer = {};
                } else {
                    ModelEffects::Hold(Owner::Crush, s.lodged.visual, ModelEffects::kForgeHammer, s.lodged.at, 1, s.lodged.yaw);
                }
            }
            for (std::size_t i = s.fissures.size(); i-- > 0;) {
                auto& trace = s.fissures[i];
                if (trace.until <= s.now || !Current(s, *s.owners[i])) {
                    RemoveTrace(s, i);
                    continue;
                }
                for (std::size_t j = 0; j < trace.path.size(); j += 2) {
                    // Separate ids from pillars and the airborne hammer.
                    const auto key = (Epoch{ 1 } << 63) | (i << 8) | j;
                    ModelEffects::Hold(Owner::Crush, key, ModelEffects::kFireEmbers, Position(trace.path[j]), 0.55f);
                }
            }
        }

        void Repeat(Session& s, Job& job)
        {
            // Start aftershocks only after a successful landing, not on an
            // aborted cast. Never queue the motion, return, payment or lodging twice.
            if (!job.echoes && !job.directional) return;
            auto source = job.source;
            Point at = job.to;
            const auto area = source->AftershockArea();
            if (area != source->areaMod) {
                auto copy = std::make_shared<Cast>(*source);
                copy->SetSlamArea(area, job.from, at);
                source = std::move(copy);
            }
            const auto queue = [&](Point center, unsigned delay) {
                if (s.jobs.size() >= kQueueLimit) return;
                Job echo;
                echo.source = source;
                echo.from = job.from;
                echo.to = center;
                echo.due = s.now + 0.30 * delay;
                echo.repeat = true;
                s.jobs.push_back(std::move(echo));
            };
            for (unsigned i = 1; i <= job.echoes && s.jobs.size() < kQueueLimit; ++i) queue(at, i);
            if (job.directional) {
                // Only Leap Slam qualifies. Match the native 2.8 m spacing
                // while rejecting obstructed or unsupported landing points.
                auto* player = Player::GetSingleton();
                const Point ahead = Facing(player) * (28.0f * kScale);
                const Point side{ ahead.y, -ahead.x, 0 };
                for (const auto& next : { at + ahead, at + side, at - side })
                    if (const auto ground = Ground(player, at, next)) queue(*ground, 1);
                job.directional = false;
            }
            job.echoes = 0;
        }

        bool WaveStep(Session& s, Job& job)
        {
            const auto& c = *job.source;
            const bool sunder = c.data.kind == Kind::Sunder;
            const auto length = static_cast<float>(sunder ? c.data.WaveLength(job.step, c.areaMod) * kScale : c.Radius());
            const auto from = job.from;
            const Point delta{ job.to.x - from.x, job.to.y - from.y, 0 };
            const float distance = delta.Length();
            if (!(distance > 0)) return true;
            const auto direction = delta / distance;
            const auto advance = std::min(distance, length);
            const auto ground = Follow(Player::GetSingleton(), from, from + direction * advance);
            const float moved = std::hypot(ground.x - from.x, ground.y - from.y);
            const bool barred = moved < advance - 1;
            if (barred && moved < 30) return true;
            Repeat(s, job);
            job.from = ground;
            const auto center = sunder ? (ground + from) * 0.5f : ground;
            // The radius grows with each wave, so the far end is as wide as it is long.
            const double radius = sunder ? length : c.Radius();
            BreakGround(center, radius, direction);
            if (!job.step) SoundEffects::Play(Cue::GroundBreak, center);
            job.wave.Step();
            const auto extra = c.data.SpikeMultiplier(static_cast<unsigned>(s.pillars.size()));
            std::vector<std::pair<ID, Point>> bursts;
            bool contacted = false;
            Area(s, c, center, radius, [&](Actor* actor) {
                const auto id = actor->GetFormID();
                const auto at = actor->GetPosition();
                if (!job.wave.Touch(id) || !Strike(s, c, actor, center, Effect::Attack, extra)) return;
                if (!contacted) {
                    BladePillarRuntime::OnSlam(actor, radius);
                    contacted = true;
                }
                if (sunder && job.wave.Emit(c.data.limit)) bursts.emplace_back(id, at);
            });
            for (const auto& [source, at] : bursts) {
                ShockWave(at, c.Radius(true));
                Area(s, c, at, c.Radius(true), [&](Actor* actor) {
                    if (job.wave.Shock(source, actor->GetFormID())) Strike(s, c, actor, at, Effect::Shock, 1);
                });
            }
            SignalSlam(s, center, radius, nullptr);
            g_waveSteps.store(++job.step);
            if (sunder && barred) return true;
            if (!sunder && (barred || advance >= distance - 1 || job.step >= 16)) {
                while (s.pillars.size() >= c.data.limit) {
                    ModelEffects::Drop(Owner::Crush, s.pillars.front().visual);
                    s.pillars.erase(s.pillars.begin());
                }
                s.pillars.push_back({ job.source, ground, s.now + c.data.duration * c.duration, ++s.serial });
                BreakGround(ground, 55.0);
                SoundEffects::Play(Cue::GroundBreak, ground);
                return true;
            }
            if (sunder && job.step >= c.data.count) return true;
            job.due = s.now + 0.075;
            return false;
        }

        void Impact(Session& s, const Cast& c, Point center)
        {
            const auto radius = c.Radius();
            const bool fiery = c.data.kind == Kind::ForgeHammer;
            const bool leap = c.data.kind == Kind::LeapSlam;
            if (fiery) Flame(center, radius);
            else if (leap) ModelEffects::Play(ModelEffects::kLeapLand, center,
                static_cast<float>(radius / ModelEffects::kModelRadius), Core::kLeapLandSec);
            else BreakGround(center, radius);
            SoundEffects::Play(fiery ? Cue::ForgeSlam : leap ? Cue::LeapLand : Cue::GroundBreak, center);
            // 선대의 힘이 실린 강타. 혼이 같은 자리를 함께 내리친다.
            if (c.ancestor.boosted) {
                ModelEffects::Play(ModelEffects::kEchoSlash, center + Point{ 0, 0, 50 },
                    static_cast<float>(radius / ModelEffects::kModelRadius), Core::kEchoSlashSec, Facing(Player::GetSingleton()));
                SoundEffects::Play(Cue::EchoStrike, center);
            }
            bool notified = false;
            Area(s, c, center, radius, [&](Actor* actor) {
                if (Strike(s, c, actor, center, Effect::Attack, 1) && !notified) {
                    BladePillarRuntime::OnSlam(actor, radius);
                    notified = true;
                }
            });
            SignalSlam(s, center, radius, nullptr);
        }

        // The cost is paid when the skill starts. Walking off or an enemy stepping onto the spot
        // shortens the leap. With no room left the player jumps and slams in place.
        void TakeOff(Session& s, Job& job)
        {
            job.airborne = true;
            auto* player = Player::GetSingleton();
            if (!CanMove(player, false)) return;
            const auto here = player->GetPosition();
            std::optional<Point> at;
            for (const float share : { 1.0f, 0.8f, 0.6f, 0.4f })
                if (at = Landing(player, here, here + (job.to - here) * share); at) break;
            const auto to = at.value_or(here);
            // 발이 땅에 닿은 뒤에 내려찍는다.
            constexpr double kAloft = (Core::kLeapLand - Core::kLeapTakeoff) / (Core::kLeapImpact - Core::kLeapTakeoff);
            SkillMotion::Glide(to, (job.due - s.now) * kAloft, Core::LeapPeak(here.GetDistance(to)));
            ModelEffects::Play(ModelEffects::kLeapLaunch, here, player->GetScale(), Core::kLeapLaunchSec);
            SoundEffects::Play(Cue::LeapLaunch, here);
        }

        bool Advance(Session& s, Job& job)
        {
            const auto& c = *job.source;
            const auto kind = c.data.kind;
            auto* player = Player::GetSingleton();
            if (!Current(s, c)) {
                if (!job.repeat && kind == Kind::ForgeHammer) {
                    if (!job.returning) Cooldown(s, c);
                    s.flying = 0;
                    s.bareUntil = 0;  // 다음 갱신에 손의 무기를 다시 보인다
                }
                if (job.visual) ModelEffects::Drop(Owner::Crush, job.visual);
                return true;
            }
            if (kind == Kind::ForgeHammer && !job.repeat && s.now < job.start) {
                if (job.returning) {
                    StirHammer(job, job.start - s.now);
                } else {
                    g_inHand = { job.visual, true, HammerWay(job) };
                    PoseHammer();
                }
            }
            if (kind == Kind::ForgeHammer && !job.repeat && s.now >= job.start) {
                if (job.returning && !job.airborne) {
                    job.airborne = true;
                    ModelEffects::Play(ModelEffects::kSnapFire, job.from, 0.7f, 0.45f);
                    SoundEffects::Play(Cue::CollectFire, job.from);
                } else if (!job.returning && g_inHand.visual == job.visual) {
                    job.grip = g_inHand.grip;
                    job.lean = g_inHand.lean;
                }
                const float part = static_cast<float>(std::clamp((s.now - job.start) / (job.due - job.start), 0.0, 1.0));
                const auto at = job.from + (job.to - job.from) * part;
                FlyHammer(job, part);
                if (job.returning) {
                    const auto delta = at - job.from;
                    const auto steps = static_cast<unsigned>(std::clamp(std::ceil(delta.Length() / 70.0f), 1.0f, 32.0f));
                    for (unsigned i = 1; i <= steps; ++i) {
                        const auto sample = job.from + delta * (static_cast<float>(i) / static_cast<float>(steps));
                        Area(s, c, sample, c.Radius(), [&](Actor* actor) {
                            if (job.wave.Touch(actor->GetFormID())) Strike(s, c, actor, sample, Effect::Return, 1);
                        });
                    }
                }
            }
            if (kind == Kind::LeapSlam && !job.repeat && !job.airborne && s.now >= job.start) TakeOff(s, job);
            if (s.now < job.due) return false;
            if (job.visual) ModelEffects::Drop(Owner::Crush, job.visual);
            if (kind == Kind::Sunder || kind == Kind::Earthshatter) return WaveStep(s, job);
            if (kind == Kind::ArmourBreaker) {
                const auto actor = job.target.get();
                if (Eligible(s, actor.get(), job.directAim) && player->GetPosition().GetDistance(actor->GetPosition()) <= c.contact.reach * kScale &&
                    Clear(player, player->GetPosition() + kChest, ProjectileGeometry::ActorAimCenter(actor.get()))) {
                    ArmourStrike(s, c, actor.get(), job.directAim);
                }
                return true;
            }
            if (!job.repeat && kind == Kind::LeapSlam) {
                if (!CanMove(player, false, true)) return true;
                // The slam lands where the flight really ended.
                SkillMotion::Arrive();
                if (!Current(s, c)) return true;
                job.to = player->GetPosition();
            }
            if (!job.repeat && kind == Kind::ForgeHammer) {
                s.flying = 0;
                if (job.returning) {
                    ModelEffects::Play(ModelEffects::kSnapFire, player->GetPosition() + Point{ 0, 0, 95 }, 0.4f, 0.45f);
                    return true;
                }
                if (!Clear(player, job.from + kChest, job.to + kChest)) {
                    Cooldown(s, c);
                    return true;
                }
                s.hammer = { c.Gem(), s.now + c.data.duration * c.duration };
                const auto way = HammerWay(job);
                s.lodged = { job.source, job.to, s.hammer.until, job.visual, std::atan2(way.y, way.x) };
            }
            Repeat(s, job);
            Impact(s, c, job.to);
            return true;
        }

        bool ShieldPayment(const Cast& c, bool spend)
        {
            auto* player = Player::GetSingleton();
            auto* av = player->AsActorValueOwner();
            if (!av || !c.Skill().CostPerSecond()) return false;
            const auto& stats = *c.stats;
            auto cost = Core::ComputeSkillResourceCost(c.Skill(), stats,
                CombatHooks::GetBaseSkyrimMaxMagicka(player), av->GetPermanentActorValue(RE::ActorValue::kHealth));
            // Both the per-second drain and pulse frequency scale with speed.
            // Their ratio is invariant. Pay before each pulse, including the first.
            cost.health *= c.data.shield.cycle;
            cost.magicka *= c.data.shield.cycle;
            if (!cost.CanPayMagicka(CombatHooks::SpendableMagicka(*av)) ||
                !cost.CanPayHealth(av->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(stats, player)))
                return false;
            if (!spend) return true;
            if (cost.health > 0) {
                const double hp = PassiveRuntime::SpendOverflow(stats, player, cost.health);
                if (hp > 0) av->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage, RE::ActorValue::kHealth, -static_cast<float>(hp));
            }
            if (cost.magicka > 0) CombatHooks::SpendMagicka(*av, cost.magicka);
            return true;
        }

        void Channel(Session& s)
        {
            if (!s.channel) return;
            auto* player = Player::GetSingleton();
            const auto stop = [&] { s.channel.reset(); s.blocking = s.drumming = false; };
            if (!Current(s, *s.channel) || !CanMove(player, true)) return stop();
            if (!player->IsBlocking()) {
                if (s.blocking || s.now >= s.raiseBy) stop();
                return;
            }
            // 무기를 들어 올렸다가 방패를 치는 순간 울린다. 한 번 치는 동작은 다음에 칠 때까지보다 길지 않다.
            const double stroke = std::clamp(s.channel->data.shield.Interval(s.channel->speed), 0.3, 0.8);
            const double raise = Core::ContactSec(stroke, Core::kDrumContact);
            if (!s.blocking) {
                s.blocking = true;
                s.nextPulse = std::max(s.nextPulse, s.now + raise);
            }
            if (!s.drumming && s.now >= s.nextPulse - raise) {
                s.drumming = true;
                SkillMotion::Drum(stroke);
            }
            if (s.now < s.nextPulse) return;
            s.drumming = false;
            const auto snap = g_engine->GetSnapshot();
            if (snap && snap != s.channel->stats) s.channel = Prepare(s.channel->slot, *snap);
            const auto source = s.channel;
            if (!source || !ShieldPayment(*source, true)) {
                RE::SendHUDMessage::ShowHUDMessage(POE_MOD_TITLE ": 공명하는 방패를 유지할 자원이 부족합니다.");
                return stop();
            }
            s.nextPulse = s.now + source->data.shield.Interval(source->speed);
            g_shieldPulses.fetch_add(1);
            const auto at = player->GetPosition();
            ShockWave(at, source->Radius());
            SoundEffects::Play(Cue::IronNova, at);
            PassiveRuntime::Record(Core::PassiveCondition::Attacked, s.scene.generation);
            Pulse(s, *source, at, Effect::Attack);
        }

        void Magma(Session& s, double dt)
        {
            const auto stats = g_engine->GetSnapshot();
            if (s.magma && !Current(s, *s.magma)) {
                s.magma.reset();
                s.lava = {};
            }
            if (stats && stats->gemGeneration == 1 && (!s.magma || s.magma->stats != stats)) {
                const auto& slots = stats->slotStats;
                const auto it = std::ranges::find_if(slots, [](const auto& skill) {
                    return skill.auraActive && skill.gemId == "gem.MagmaBarrier";
                });
                s.magma = it == slots.end() ? nullptr : Prepare(static_cast<std::uint8_t>(it - slots.begin()), *stats);
            }
            const auto& m = s.magma;
            if (!m) {
                s.spray.reset();
                s.lava = {};
                return;
            }
            s.lava.Advance(m->Gem(), m->hands.shield, dt, m->data.shield.Interval(m->speed));
            const bool full = s.lava.fraction >= 1;
            if (full && !std::exchange(s.lavaFull, full)) SoundEffects::Play(Cue::RemnantFire, Player::GetSingleton()->GetPosition());
            s.lavaFull = full;
            if (full) {
                const auto at = Player::GetSingleton()->GetPosition() + kChest + Facing(Player::GetSingleton()) * 32;
                ModelEffects::Hold(Owner::Crush, 0, ModelEffects::kRemnantFire, at, 0.35f);
            }
            // A damage hook only claims the charge. Apply its results on the
            // next update so death callbacks cannot recurse into that same hook.
            const auto source = std::exchange(s.spray, {});
            if (!source || !Current(s, *source)) return;
            const auto at = s.sprayAt;
            const auto facing = s.sprayFacing;
            PassiveRuntime::GainCharge(*stats, Core::ChargeKind::Endurance, 1, s.scene.generation);
            SoundEffects::Play(Cue::FireSpray, at);
            for (const float angle : { -0.87f, 0.0f, 0.87f }) {
                const auto heading = ProjectileGeometry::RotateYaw(facing, angle);
                Flame(at + heading * static_cast<float>(source->Radius() * 0.45), source->Radius() * 0.5);
            }
            Area(s, *source, at, source->Radius(), [&](Actor* actor) {
                const auto d = actor->GetPosition() - at;
                if (source->data.shield.InCone(d.x * facing.x + d.y * facing.y, d.x * facing.y - d.y * facing.x))
                    Strike(s, *source, actor, at, Effect::Attack, 1);
            });
        }

        std::string Check(const Session& s, std::uint8_t index, const Stats& stats)
        {
            if (stats.gemGeneration != 1 || index >= stats.slotStats.size())
                return POE_MOD_TITLE ": 활성 스킬 칸을 확인하세요.";
            const auto& skill = stats.slotStats[index];
            const auto kind = Crush::Identify(skill.gemId);
            auto* player = Player::GetSingleton();
            if (kind == Kind::None || kind == Kind::MagmaBarrier || !Usable(skill))
                return POE_MOD_TITLE ": 이 젬은 지금 사용할 수 없습니다.";
            const auto held = Held(player);
            if (!Crush::Compatible(kind, held.main, held.off, held.shield != 0, stats.localShieldArmour))
                return Crush::IsShield(kind) ? POE_MOD_TITLE ": 방어도가 있는 방패와 한손 근접 무기를 장착하세요." :
                    POE_MOD_TITLE ": 한손 철퇴나 전투망치를 장착하세요. 쌍수라면 양손 모두 철퇴가 필요합니다.";
            if (s.channel || s.now < s.busy || s.jobs.size() >= kQueueLimit)
                return POE_MOD_TITLE ": 진행 중인 공격이나 방어를 마친 뒤 사용하세요.";
            if (kind == Kind::ForgeHammer && (s.flying || (s.hammer.gem && !s.hammer.Recallable(skill.gemInstanceId, s.now))))
                return POE_MOD_TITLE ": 먼저 던진 망치를 확인하세요.";
            if (!CanMove(player, Crush::IsShield(kind)))
                return POE_MOD_TITLE ": 무기를 뽑고 움직일 수 있는 상태에서 사용하세요.";
            return {};
        }

        std::string Aim(Job& job, const Session& s, const Point& origin, const Point& direction)
        {
            auto* player = Player::GetSingleton();
            const auto& c = *job.source;
            const auto& data = c.data;
            const auto kind = data.kind;
            job.from = player->GetPosition();
            Point dir{ direction.x, direction.y, 0 };
            if (!std::isfinite(origin.Length()) || !(std::isfinite(direction.Length()) && direction.Length() > 0.01f))
                return POE_MOD_TITLE ": 공격 방향을 확인하세요.";
            dir = dir.Length() > 0.1f ? dir / dir.Length() : Facing(player);
            if (kind == Kind::Sunder) {
                job.to = job.from + dir * static_cast<float>(data.WaveReach(c.areaMod) * kScale);
            } else if (kind == Kind::Earthshatter) {
                job.to = job.from + dir * static_cast<float>(data.reach * kScale);
            } else if (kind == Kind::ForgeHammer && s.hammer.gem) {
                if (!s.hammer.Recallable(c.Gem(), s.now) || !Current(s, *s.lodged.source) ||
                    !Clear(player, s.lodged.at + kChest, job.from + kChest))
                    return POE_MOD_TITLE ": 망치가 보이는 곳에서 회수하세요.";
                job.returning = true;
                job.to = job.from;
                job.from = s.lodged.at;
                return {};
            } else {
                RE::NiPointer<Actor> enemy;
                if (kind == Kind::ArmourBreaker) {
                    enemy = ProjectileRuntime::FindDirectAim(origin, direction);
                    job.directAim = static_cast<bool>(enemy);
                }
                if (!enemy) enemy = ProjectileRuntime::FindAimed(ProjectileRuntime::AimedAt::Enemy, origin, direction);
                const bool valid = Eligible(s, enemy.get(), job.directAim);
                if (kind == Kind::ArmourBreaker) {
                    if (!valid || job.from.GetDistance(enemy->GetPosition()) > c.contact.reach * kScale ||
                        !Clear(player, job.from + kChest, ProjectileGeometry::ActorAimCenter(enemy.get())))
                        return POE_MOD_TITLE ": 철퇴가 닿는 거리에서 적을 조준하세요.";
                    job.target = enemy->GetHandle();
                    return {};
                }
                const auto range = kind == Kind::LeapSlam ? kLeapRange : static_cast<float>(data.reach * kScale);
                Point at;
                if (valid && job.from.GetDistance(enemy->GetPosition()) <= range) {
                    at = enemy->GetPosition();
                    if (kind == Kind::LeapSlam) {
                        const Point delta{ at.x - job.from.x, at.y - job.from.y, 0 };
                        const auto length = delta.Length();
                        const auto travel = ProjectileGeometry::ApproachDistance(job.from, enemy.get(), length);
                        if (travel < ProjectileGeometry::kShortestDash) return POE_MOD_TITLE ": 착지할 공간이 부족합니다.";
                        at -= delta * ((length - travel) / length);
                    }
                } else if (!ProjectileRuntime::FindTotemGround(origin, direction, range, at)) {
                    at = job.from + dir * range;
                }
                if (kind == Kind::LeapSlam) {
                    const auto to = Landing(player, job.from, at);
                    if (!to) return POE_MOD_TITLE ": 안전하게 도약할 평탄하고 트인 지면을 조준하세요.";
                    job.to = *to;
                } else {
                    const auto to = Ground(player, job.from, at);
                    if (!to || job.from.GetDistance(*to) > range + 1)
                        return POE_MOD_TITLE ": 망치가 닿는 가까운 지면을 조준하세요.";
                    job.to = *to;
                }
                return {};
            }
            if (!Ground(player, job.from, job.from + dir * 60)) return POE_MOD_TITLE ": 앞쪽 지면이 막혀 있습니다.";
            return {};
        }
    }

    void Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config,
        Core::SkillSystem* skills)
    {
        g_pack = pack;
        g_engine = engine;
        g_config = config;
        g_skills = skills;
        BodyBend::OnDraw(&FollowHand);
        Reset();
    }

    void Reset()
    {
        g_session.store(nullptr);
    }

    void Tick(double dt)
    {
        g_thread.store(REX::W32::GetCurrentThreadId());
        if (!(dt > 0) || !std::isfinite(dt)) return;
        const auto scene = FieldScene::Current();
        auto s = g_session.load();
        const bool ready = scene && ModState::AllowsGameplay() && g_engine && g_skills && g_pack && g_config;
        BareHand(ready && s && s->scene == *scene && s->now < s->bareUntil);
        g_inHand.held = false;
        if (!ready) {
            if (s && g_skills && ModState::AllowsGameplay()) EndUnrecalledHammer(*s);
            Reset();
            return;
        }
        if (!s || s->scene != *scene) {
            if (s) EndUnrecalledHammer(*s);
            auto fresh = std::make_shared<Session>();
            fresh->scene = *scene;
            if (!g_session.compare_exchange_strong(s, fresh)) return;
            s = std::move(fresh);
        }
        s->now += dt;
        UpdateGround(*s);
        ProcessSignals(*s);
        Channel(*s);
        Magma(*s, dt);
        if (s->jobs.empty()) return;
        std::vector<Job> batch;
        batch.swap(s->jobs);
        for (auto& job : batch) {
            if (g_session.load() != s) break;
            if (!Advance(*s, job)) s->jobs.push_back(std::move(job));
        }
    }

    std::string WhyNotReady(std::uint8_t slot, const Stats& stats)
    {
        const auto s = Live();
        return s ? Check(*s, slot, stats) : POE_MOD_TITLE ": 전투 상태를 확인하고 있습니다.";
    }

    bool CanRecall(Epoch instance)
    {
        const auto s = Live();
        return s && s->hammer.Recallable(instance, s->now) && Current(*s, *s->lodged.source);
    }

    bool ActiveBlock(Epoch generation)
    {
        const auto s = Live();
        return s && s->scene.generation == generation && s->blocking && s->channel &&
            Player::GetSingleton()->IsBlocking() && Current(*s, *s->channel);
    }

    void OnBlock(Actor* attacker, const RE::HitData& hit, Epoch generation)
    {
        using F = RE::HitData::Flag;
        const auto s = Live();
        if (!s || generation != s->scene.generation || !s->magma || s->spray ||
            !hit.flags.any(F::kBlocked) || hit.flags.any(F::kPredictDamage, F::kBlockWithWeapon, F::kExplosion) ||
            !s->scene.Eligible(attacker) || !Current(*s, *s->magma)) return;
        auto* player = Player::GetSingleton();
        if (!s->lava.Consume(s->magma->Gem(), s->magma->hands.shield, player->IsBlocking())) return;
        s->spray = s->magma;
        s->sprayAt = player->GetPosition();
        s->sprayFacing = Facing(player);
    }

    unsigned WaveStepsForTest() { return g_waveSteps.load(); }
    unsigned ShieldPulsesForTest() { return g_shieldPulses.load(); }

    void OnWarcry(double radius)
    {
        if (const auto s = Live(); s && radius > 0 && std::isfinite(radius) && s->signals.size() < kQueueLimit)
            s->signals.push_back({ Player::GetSingleton()->GetPosition(), radius, true });
    }

    void OnSlam(Actor* target, double radius)
    {
        const auto s = Live();
        if (s && target && !target->IsDeleted() && FieldScene::World(target) == s->scene.world && radius > 0 &&
            std::isfinite(radius) && !s->fissures.empty() && s->signals.size() < kQueueLimit)
            s->signals.push_back({ target->GetPosition(), radius });
    }

    std::string Use(std::uint8_t slot, const Stats& stats, const Point& origin, const Point& direction)
    {
        const auto s = Live();
        if (!s) return POE_MOD_TITLE ": 전투 상태를 확인하고 있습니다.";
        if (auto why = Check(*s, slot, stats); !why.empty()) return why;
        auto c = Prepare(slot, stats);
        if (!c || !Current(*s, *c)) return POE_MOD_TITLE ": 스킬이나 무기가 변경되었습니다. 다시 시도하세요.";
        const auto kind = c->data.kind;
        const auto generation = s->scene.generation;
        if (kind == Kind::ResonatingShield) {
            if (!ShieldPayment(*c, false)) return POE_MOD_TITLE ": 공명하는 방패를 시작할 자원이 부족합니다.";
            s->channel = c;
            s->raiseBy = s->now + 1.5;
            s->nextPulse = s->now;
            s->blocking = s->drumming = false;
            if (!Player::GetSingleton()->IsBlocking())
                RE::SendHUDMessage::ShowHUDMessage(POE_MOD_TITLE ": 방어를 누르고 있으면 방패가 공명합니다.");
            return {};
        }

        const bool avatar = RallyRuntime::AncestralActive(generation);
        bool strikeReady = false;
        if (kind == Kind::ArmourBreaker) {
            // Preview the same reach used on impact. A rejected aim must not
            // consume the strike interval, an attack charge or an offhand turn.
            const auto& skill = c->Skill();
            strikeReady = avatar || (skill.supportDamage.ancestralStrikeIntervalSec > 0 &&
                SpiritRuntime::GetView(c->Gem()).strikeWait <= 0);
            c->contact = c->data.Contact(strikeReady ? skill.ancestralAreaOfEffectMod : skill.areaOfEffectMod,
                stats.passiveAilments.weaponNodes, stats.twoHandMelee);
        }
        Job job;
        job.source = c;
        if (auto why = Aim(job, *s, origin, direction); !why.empty()) return why;
        const double distance = job.from.GetDistance(job.to);
        const double period = c->data.Time(c->rate, c->speed, kind == Kind::LeapSlam ? distance / kLeapRange : 0);
        if (!(period > 0 && std::isfinite(period)) || !Current(*s, *c))
            return POE_MOD_TITLE ": 스킬을 사용할 수 없습니다.";
        if (strikeReady && !SpiritRuntime::TakeAncestral(c->Skill(), generation))
            return POE_MOD_TITLE ": 선대 강화 상태가 바뀌었습니다. 다시 조준하세요.";
        const double duration = period / (job.returning ? c->data.recallSpeed : 1);
        job.start = s->now + duration * (kind == Kind::LeapSlam ? Core::kLeapTakeoff : 0.38);
        job.due = s->now + duration * (kind == Kind::Sunder ? Core::kSunderContact : Core::kLeapImpact);
        if (kind == Kind::ForgeHammer) {
            // 돌아오는 길이 몇 장뿐이면 어디로 갔는지 보이지 않는다.
            job.due = job.start + std::max(job.returning ? 0.25 : 0.045, distance / (c->data.hammerSpeed * kScale));
            if (job.returning) {
                if (s->hammer.Finish(s->now, true, false) != Crush::HammerEnd::Recall)
                    return POE_MOD_TITLE ": 회수할 망치가 없습니다.";
                job.yaw = s->lodged.yaw;
                job.visual = s->lodged.visual;
                s->lodged = {};
            }
            s->flying = c->Gem();
            if (!job.returning) {
                job.visual = ++s->serial;
                s->bareUntil = s->now + duration;
            }
        }
        using Motion = Core::SkillMotion;
        if (kind == Kind::LeapSlam) SkillMotion::Play(Motion::Leap, duration);
        else if (kind == Kind::Sunder) SkillMotion::Play(Motion::Sunder, duration);
        else if (kind != Kind::ForgeHammer) SkillMotion::Play(Motion::Smash, duration);
        else if (job.returning) SkillMotion::Play(Motion::Raise, std::max(0.6, duration));
        else SkillMotion::Play(Motion::Hurl, (job.start - s->now) / Core::kHurlRelease);  // 팔을 다 뻗는 순간 망치가 날아간다
        SkillMotion::Face(direction);
        if (kind == Kind::ArmourBreaker && c->hands.Dual()) {
            c->left = s->left;
            s->left = !s->left;
        }
        s->busy = s->now + duration;
        if (kind == Kind::Sunder || kind == Kind::Earthshatter) g_waveSteps.store(0);
        PassiveRuntime::Record(Core::PassiveCondition::Attacked, s->scene.generation);
        c->bonus = WarcryRuntime::TakeAttack(true, generation);
        const bool slam = Crush::IsSlam(kind) && !job.returning;
        const auto boost = slam ? NativeAttackRuntime::TakeSlamBoost(stats, generation, Crush::CreatesFissure(kind),
            c->augment.ancestralBoostIntervalSec) : Core::SlamSequence::Result{};
        c->ancestor = Crush::Ancestral::ForUse(kind, strikeReady || boost.ancestral, avatar, job.returning);
        if (slam) {
            if (c->ancestor.boosted) c->SetSlamArea(c->Skill().ancestralAreaOfEffectMod, job.from, job.to);
            job.directional = boost.aftershocks;
            job.echoes = Core::SlamAftershockCount(stats.passiveAilments, true, c->augment.aftershockChancePct,
                Roll() * 100, c->ancestor.boosted || c->bonus.firePct > 0 || c->bonus.chaosPct > 0);
        }
        s->jobs.push_back(std::move(job));
        return {};
    }
}
