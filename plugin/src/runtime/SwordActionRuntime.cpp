#include "PCH.h"
#include "runtime/BodyLook.h"
#include "runtime/SwordActionRuntime.h"

#include "core/BladePillar.h"
#include "core/BowGemStats.h"
#include "core/Config.h"
#include "core/DamageConversion.h"
#include "core/GemForms.h"
#include "core/MapSystem.h"
#include "runtime/RallyRuntime.h"
#include "runtime/SpiritRuntime.h"
#include "core/PowerSkills.h"
#include "core/RulesPack.h"
#include "core/SwordActions.h"
#include "core/BuffShow.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/BladePillarRuntime.h"
#include "runtime/BloodLossRuntime.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FieldScene.h"
#include "runtime/HitImpact.h"
#include "runtime/MetaRuntime.h"
#include "runtime/ModState.h"
#include "runtime/ModelEffects.h"
#include "runtime/MonsterRuntime.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "runtime/ProjectileGeometry.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SoundEffects.h"
#include "runtime/SkillCues.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SkillMotion.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <memory>
#include <mutex>
#include <numbers>
#include <random>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Runtime::SwordSkillRuntime
{
    namespace
    {
        namespace Sword = Core::SwordSkills;
        using Action = Sword::Action;
        using Actor = RE::Actor;
        using Player = RE::PlayerCharacter;
        using Point = RE::NiPoint3;
        using ID = RE::FormID;
        using Stats = Core::StatSnapshot;
        using Serial = std::uint64_t;
        using Kind = Core::DamageType;
        constexpr float kScale = static_cast<float>(Core::kPoe2ToSkyrimDistanceScale);
        const Point kChest{ 0, 0, 58 };
        const Core::DataPack* g_pack{};
        Core::StatEngine* g_engine{};
        const Core::Config* g_config{};
        std::atomic<std::uint32_t> g_thread{};
        std::atomic<Serial> g_epoch{ 1 }, g_nextSwing{}, g_action{};
        std::array<std::array<std::atomic<Serial>, 2>, 2> g_swing{};
        std::atomic<Serial> g_activeShock{};
        thread_local bool g_heraldHit{};

        struct Plan
        {
            FieldScene scene;
            Serial epoch{};
            std::shared_ptr<const Stats> snapshot;
            std::uint8_t slot{};
            Sword::ActionData data;
            ID weapon{}, paired{};
            std::array<Core::InventoryItemKey, 2> keys{};
            Core::WarcryEmpowerment warcry;
            Serial action{};
            bool left{}, ancestral{}, avatarFire{};
            const auto& Skill() const { return snapshot->slotStats[slot]; }
            Serial Instance() const { return snapshot ? Skill().gemInstanceId : 0; }
            float Radius(double base) const
            {
                const auto area = ancestral ? Skill().ancestralAreaOfEffectMod : Skill().areaOfEffectMod;
                return static_cast<float>(Core::PobCalcRadius(base, area)) * kScale;
            }
        };

        struct Buff
        {
            Plan plan;
            Sword::Empowerment effect;
        };
        struct AfterHit
        {
            Plan plan;
            Point at{}, direction{};
            unsigned count{};
            bool critical{};
            Sword::EchoOrigin origin{};
            ID ancestralPrimary{};
            Core::NativeHitOrder order{};
        };
        // 누른 뒤 칼이 닿기를 기다리는 공격
        struct Windup
        {
            Plan plan;
            Point at{}, direction{};
            std::vector<Point> path;  // 대지 분리가 갈라 나갈 길, 찢는 질주의 두 끝
            bool spent{};             // 격분을 썼다
            bool readied{};           // 자세를 잡고 썼다
            double wait{};
            double lunge{}, dash{};   // 찢는 질주가 튀어 나갈 때까지와 나아가는 시간
            double again{};           // 첫 베기에서 두 번째 베기까지. 검투사의 기량은 한 바퀴 도는 동안 두 검이 차례로 지난다
            // 두 베기가 나눠 쓰는 것
            Sword::AncestralEchoes echoes{};
            Serial order{};
            unsigned struck{};
            bool blood{}, sand{};
        };
        struct PairedEcho
        {
            Serial swing{};
            AfterHit fallback;
        };
        struct Element
        {
            Plan plan;
            Point at{}, direction{};
            Core::SandDisk disk;
            Core::BladePillarTime pillar;
            Core::BladePillarRules rules;
            double remaining{}, pulse{};
            Serial visual{};
        };
        struct Loss
        {
            RE::ActorHandle actor;
            Sword::DashLoss loss;
            std::shared_ptr<const Stats> stats;
            unsigned charges{};
        };
        struct StrikeUse
        {
            Plan plan;
            Serial revision{}, swing{};
            ID victim{};
            Sword::AncestralEchoes echoes{};
            bool parried{};
        };
        struct Blades
        {
            RE::ActorHandle actor;
            Sword::WindBlades stack;
        };
        struct DeathBurst
        {
            FieldScene scene;
            Serial epoch{}, instance{};
            std::uint8_t slot{};
            Point at{};
            double loss{};
            std::shared_ptr<const Stats> stats;
        };
        std::mutex g_deathLock;
        std::vector<DeathBurst> g_deaths;

        // Only the update thread owns these effects. A reset on a worker invalidates
        // every plan immediately. A nested hit can append work but cannot invalidate
        // an element being advanced (each pass takes its own batch).
        struct State
        {
            Serial epoch{}, visual{}, stanceSwing{}, lastWave{}, lastEcho{};
            FieldScene scene;
            Buff shock, winds, echo;
            std::array<std::array<StrikeUse, 2>, 2> strikes{};
            std::array<Core::NativeSwingOrders, 2> orders{};
            Sword::BoltPool bolts;
            bool blood{}, sand{};
            double stanceGrace{}, highlight{};
            double recovery{};  // 앞선 검 공격이 끝날 때까지 남은 시간
            std::optional<Plan> stance;
            std::optional<Windup> windup;
            std::unordered_map<ID, Blades> blades;
            std::vector<Loss> losses;
            std::vector<Element> fields;
            std::vector<AfterHit> pending;
            std::optional<PairedEcho> pairedEcho;
        };
        State g_state;

        bool GameThread() { return g_thread.load() == REX::W32::GetCurrentThreadId(); }

        bool Ready(const Stats& stats)
        {
            return g_engine && g_pack && g_config && stats.gemGeneration == 1 && stats.passiveAilments.choiceRules &&
                g_pack->Generation() == 1 && SaveLoad::WorldGemGeneration() == 1 && ModState::AllowsGameplay();
        }

        Sword::Blade Held(bool left = false)
        {
            Sword::Blade b;
            b.weapon = EquipmentSync::ClassifyHeldWeapon(Player::GetSingleton(), left, &b.form);
            return b;
        }

        bool Equipped(const Core::ComputedSkillStats& slot)
        {
            return slot.gemInstanceId && (!g_config->enforceGemRequirements || slot.requirementMet) &&
                Core::GemForms::AllowsExecution(1, slot.gemId);
        }

        bool Valid(const Plan& plan)
        {
            if (!plan.snapshot || plan.epoch != g_epoch.load() || FieldScene::Current() != plan.scene) return false;
            const auto now = g_engine->GetSnapshot();
            if (!now || !Ready(*now)) return false;
            const auto& skill = now->slotStats[plan.slot];
            if (skill.gemInstanceId != plan.Instance() || skill.gemId != plan.Skill().gemId || !Equipped(skill)) return false;
            if (plan.data.kind == Action::Herald) return skill.auraActive;
            if (!now->AttackHandsReady(plan.left, plan.paired != 0)) return false;
            const auto blade = Held(plan.left);
            return blade.Valid() && blade.form == plan.weapon && blade.PairedForm(Held(!plan.left)) == plan.paired &&
                plan.keys == EquipmentSync::GetCurrentHandKeys();
        }

        std::optional<Plan> ReadPlan(const std::shared_ptr<const Stats>& stats, std::uint8_t slot)
        {
            if (!stats || !Ready(*stats) || slot >= stats->slotStats.size()) return {};
            const auto scene = FieldScene::Current();
            const auto& skill = stats->slotStats[slot];
            if (!scene || !Equipped(skill)) return {};
            const auto saved = SaveLoad::GetStateCopy();
            const auto& gem = saved.slots[slot].gem;
            if (!saved.slots[slot].occupied || gem.instanceId != skill.gemInstanceId || gem.gemId != skill.gemId) return {};
            const auto* def = g_pack->FindGem(skill.gemId, 1, stats->SkillQuality(gem.quality));
            if (!def) return {};
            const auto data = Sword::ActionData::Read(*def, skill.level, skill.areaOfEffectMod,
                stats->skillDurationMultiplier * skill.supportDamage.durationMult);
            if (!data) return {};
            const auto held = Held();
            Plan plan{ *scene, g_epoch.load(), stats, slot, *data, held.form, held.PairedForm(Held(true)),
                EquipmentSync::GetCurrentHandKeys(), {} };
            if (data->kind == Action::Gladiator && !plan.paired) return {};
            if (!Valid(plan)) return {};
            return plan;
        }

        double Roll()
        {
            static thread_local std::mt19937_64 rng{ std::random_device{}() };
            return std::uniform_real_distribution<double>(0, 1)(rng);
        }

        double Health(Actor* target)
        {
            const auto* av = target ? target->AsActorValueOwner() : nullptr;
            return av ? av->GetActorValue(RE::ActorValue::kHealth) : 0.0;
        }

        Core::MonsterRarity Rarity(Actor* target)
        {
            const auto profile = MonsterRuntime::GetProfileCopy(target->GetFormID());
            return profile ? profile->rarity : Core::MonsterRarity::Normal;
        }

        bool Visible(Point from, Point to)
        {
            auto* player = Player::GetSingleton();
            if (!player || !player->GetParentCell() || !player->GetParentCell()->GetbhkWorld()) return false;
            const auto v = to - from;
            const float length = v.Length();
            return std::isfinite(length) && (length <= 1 ||
                ProjectileRuntime::WallDistance(player, from, v / length, length) >= length);
        }

        Point Facing(Point dir)
        {
            dir.z = 0;
            const auto length = dir.Length();
            if (std::isfinite(length) && length > 0.01f) return dir / length;
            const auto yaw = Player::GetSingleton()->GetAngleZ();
            return { std::sin(yaw), std::cos(yaw), 0 };
        }

        auto Targets(const FieldScene& scene, Point center, float radius)
        {
            auto out = scene.Collect(center, radius);
            std::erase_if(out, [&](const auto& t) {
                return !Visible(center + kChest, ProjectileGeometry::ActorAimCenter(t.get()));
            });
            std::ranges::sort(out, {}, [center](const auto& t) {
                return std::pair{ t->GetPosition().GetDistance(center), t->GetFormID() };
            });
            return out;
        }

        void EndShock()
        {
            if (const auto id = g_activeShock.exchange(0)) PassiveRuntime::EndGloryEffect(id);
            g_state.shock = {};
        }

        void AddBlades(Actor* actor, double physical)
        {
            auto& wind = g_state.winds;
            if (physical <= 0 || actor->IsDead() || !wind.effect.stacks || !Valid(wind.plan)) return;
            const auto handle = actor->GetHandle();
            if (!handle) return;
            auto& entry = g_state.blades[actor->GetFormID()];
            if (entry.actor != handle) entry = { handle, {} };
            entry.stack.Add(physical, wind.plan.data.windStacks);
        }

        void QueueAncestor(Sword::AncestralEchoes& echoes, unsigned portion,
            const Plan& original, Actor* actor,
            bool critical, const Sword::EchoOrigin& source, const Core::NativeHitOrder& order = {})
        {
            if (!actor || !source.stats || !source.basis || !Valid(original)) return;
            const auto count = echoes.Take(portion);
            if (!count) return;
            Plan plan = original;
            plan.data.kind = Action::Echo;
            plan.data.attack = Sword::AncestralEchoes::damage;
            plan.data.range = 1;
            const auto at = actor->GetPosition();
            g_state.pending.push_back({ plan, at, Facing(at - Player::GetSingleton()->GetPosition()),
                count, critical, source, actor->GetFormID(), order });
        }

        void QueueBladeEffects(Actor* actor, double physical, bool melee, Serial swing = 0,
            const Sword::EchoOrigin* source = nullptr, bool critical = false,
            Sword::EchoRole role = Sword::EchoRole::Ordinary, const Core::NativeHitOrder& order = {})
        {
            if (!actor || !GameThread() || g_state.epoch != g_epoch.load()) return;
            auto& s = g_state;
            if (!s.winds.effect.stacks && !s.shock.effect.stacks && !s.echo.effect.stacks && !s.pairedEcho) return;
            auto* player = Player::GetSingleton();
            if (!player) return;
            const auto at = actor->GetPosition();
            const auto dir = Facing(at - player->GetPosition());
            AddBlades(actor, physical);
            if (melee && s.shock.effect.stacks && Valid(s.shock.plan) && s.bolts.Take()) {
                s.pending.push_back({ .plan = s.shock.plan, .at = at, .direction = dir, .order = order });
            }
            if (swing && s.lastWave != swing && s.winds.effect.stacks && Valid(s.winds.plan)) {
                s.lastWave = swing;
                s.pending.push_back({ .plan = s.winds.plan, .at = player->GetPosition(), .direction = dir, .order = order });
            }
            if (!source || !source->stats || !source->basis) return;
            const auto choice = Sword::ChooseEcho(swing, s.lastEcho, s.pairedEcho ? s.pairedEcho->swing : 0,
                role, s.echo.effect.stacks && Valid(s.echo.plan));
            if (choice == Sword::EchoChoice::Skip) return;
            if (choice == Sword::EchoChoice::Replace) {
                // Keep the exact paid buff, including its charge count. Only
                // the accepted main-hand packet and target replace the fallback.
                auto& old = s.pairedEcho->fallback;
                s.pending.push_back({ std::move(old.plan), at, dir, old.count, critical, *source, 0, order });
                s.pairedEcho.reset();
                return;
            }
            s.lastEcho = swing;
            AfterHit echo{ s.echo.plan, at, dir, s.echo.effect.TakeEchoes(), critical, *source, 0, order };
            if (choice == Sword::EchoChoice::Reserve) {
                if (s.pairedEcho) s.pending.push_back(std::move(s.pairedEcho->fallback));
                s.pairedEcho = PairedEcho{ swing, std::move(echo) };
            } else {
                s.pending.push_back(std::move(echo));
            }
        }

        enum class Part { Main, Gore, Disk, Pillar, Beam, Bolt, Wave, Herald };
        struct Impact
        {
            bool hit{}, stunned{};
            double physical{};
        };

        bool Melee(Action action)
        {
            return action == Action::Dash || action == Action::Bloodied || action == Action::Gladiator || action == Action::Earthrend;
        }

        bool Attacks(Action action) { return Melee(action) || action == Action::Conduit; }

        // 보조 젬의 공격 속도는 Hit가 피해로 바꿔 곱한다. 시간에서도 줄이면 두 번 받으므로 뺀다.
        double UseSeconds(const Plan& plan)
        {
            const auto gear = EquipmentSync::GetCurrentGearSnapshot();
            const auto local = [&](std::size_t hand) {
                return std::max(0.1, 1.0 + gear[hand].stats.localIncAttackSpeedPct / 100.0);
            };
            double rate = gear[0].baseWeaponAttackRate, own = local(0);
            if (plan.paired) {
                rate = (rate + gear[1].baseWeaponAttackRate) / 2;
                own = (own + local(1)) / 2;
            }
            const auto& skill = plan.Skill();
            const double supports = skill.swordSpeedMult * std::max(0.1, 1.0 + skill.supportDamage.attackSpeedIncPct / 100.0);
            return plan.data.UseSeconds(rate, skill.attackSpeedMult / (own * supports));
        }

        Impact Hit(const Plan& plan, Actor* target, Part part, double multiplier, double loss = 0, bool offHand = false,
            Sword::AncestralEchoes* echoes = nullptr, unsigned portion = 0)
        {
            if (!Valid(plan) || !plan.scene.Eligible(target)) return {};
            const auto& stats = *plan.snapshot;
            const auto& skill = plan.Skill();
            const auto& data = plan.data;
            const bool contact = (part == Part::Main && Melee(data.kind)) || part == Part::Pillar;
            // Gore and disk sets retain melee damage and rage like Engage's
            // shockwave. A secondary pulse is not a fresh swing or parry.
            const bool melee = contact || part == Part::Gore || part == Part::Disk;
            const bool projectile = part == Part::Bolt;
            const bool herald = part == Part::Herald;
            const bool zap = part == Part::Beam || projectile || data.kind == Action::Conduit;
            const auto generation = plan.scene.generation;
            const int forced = CombatHooks::GetTestCritOverride();
            const double random = forced < 0 ? Roll() : 0.5;
            auto roll = Core::RollGrantedAttack(multiplier, stats, random, 1.0);
            const auto& passives = stats.passiveAilments;
            auto support = skill.supportDamage;
            if (plan.ancestral) support.linkedDamageIncPct += passives.weaponNodes.ancestralDamagePct;
            double chance = stats.grantedAttackCritChancePct +
                stats.bowWeaponBaseCritChancePct * support.linkedCritIncPct / 100;
            if (roll.critical && stats.grantedAttackCritMultiplier > 0) {
                for (auto& r : roll.base.byType) {
                    r.min /= stats.grantedAttackCritMultiplier;
                    r.max /= stats.grantedAttackCritMultiplier;
                }
            }
            if (herald) {
                roll.base = {};
                const auto flat = std::lerp(data.minimum, data.maximum, random) * stats.AttackDamageFactor();
                roll.base.byType[static_cast<std::size_t>(Kind::Physical)] = { flat, flat };
                chance = data.critChance * (1 + (passives.incGlobalCritChancePct + support.linkedCritIncPct) / 100.0);
                support.linkedDamageIncPct += passives.heraldDamageIncPct;
            }
            roll.critical = forced == 1 || (forced < 0 && !stats.resoluteTechnique && !skill.cannotCrit &&
                Roll() * 100 < chance * skill.critChanceMoreMult);
            if (roll.critical) {
                const double crit = 1 + std::max(0.0, stats.grantedAttackCritMultiplier - 1) * skill.critDamageBonusMoreMult;
                for (auto& r : roll.base.byType) { r.min *= crit; r.max *= crit; }
            }
            if (zap) Core::BladePillarRules::ConvertZap(roll.base);
            if (plan.avatarFire) Core::ConvertCombust(roll.base, 0.0, 0);
            auto bonus = plan.warcry;
            if (!melee) bonus.firePct = 0;
            const bool primary = part == Part::Main && contact;
            const bool strike = primary && (data.kind == Action::Gladiator || data.kind == Action::Bloodied);
            const bool ancestral = echoes && echoes->Pending(portion);
            const bool capture = strike && (ancestral || (g_state.echo.effect.stacks && g_state.lastEcho != plan.action));
            const auto criticalBonus = roll.critical ? stats.grantedTargetCritical : Core::TargetCriticalBonus{};
            auto basis = capture ? std::make_shared<Sword::EchoBasis>() : nullptr;
            auto result = ResolveNativeHit(target, roll.base, stats, {
                .attack = true, .melee = melee, .projectile = projectile, .area = !projectile && part != Part::Beam,
                .triggered = part != Part::Main, .offHand = offHand,
                .supportDamage = support, .warcry = bonus, .physicalMore = skill.swordPhysicalMult
            }, false, false, stats.dealNoElemental || skill.dealNoElemental,
                stats.passiveAilments.dealOnlyFire || skill.dealNoChaos,
                criticalBonus, nullptr, basis ? &basis->conditions : nullptr);
            const bool parried = contact && Actions::Guarded(target->GetFormID(), generation, false);
            // Engine powers do not reschedule the player's swing. Use the same
            // support-speed compensation as native weapon hits, never on a fixed pulse.
            const double speed = part == Part::Main
                ? skill.swordSpeedMult * std::max(0.1, 1.0 + support.attackSpeedIncPct / 100.0) : 1.0;
            const double scale = (herald ? skill.supportAreaDamageMult * support.deadlyHeraldMult : skill.swordHitMult) *
                (parried ? 1.5 : 1.0) * speed;
            auto& damage = result.hit;
            for (auto& r : damage.byType) { r.min *= scale; r.max *= scale; }
            const double poe = damage.TotalAverage();
            double amount = Core::ConvertOffenseHit(poe, stats.exileLevel, *g_pack, *g_config);
            // Blood Loss already uses Skyrim life. This portion never inherits crit,
            // attack scaling, conversion or flat damage from the player's weapon.
            if (herald && loss > 0 && !stats.passiveAilments.dealOnlyFire && amount > 0) {
                const double base = loss * data.lossPct / 100;
                auto& raw = damage.byType[static_cast<std::size_t>(Kind::Physical)];
                raw.min += base * poe / amount;
                raw.max += base * poe / amount;
                amount += base;
            }
            if (!(amount > 0) || !std::isfinite(amount)) return {};
            const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
            const auto type = static_cast<Kind>(strongest - damage.byType.begin());
            const auto* pen = skill.elementalPenetration ? &skill.penetrationPct : nullptr;
            const double fraction = Core::PhysicalDamageFraction(damage);
            const auto life = PassiveRuntime::TargetLife(target);
            const auto rarity = Rarity(target);
            const bool unique = SkillExecution::IsBossOrDragon(target);
            double dealt{}, physical{};
            if (!SkillExecution::DealDirectSkillDamage(target, amount, type, false, false, false,
                    fraction, &damage, pen, &stats, contact, &dealt,
                    contact && part == Part::Main ? SkillExecution::Blow(offHand) : SkillExecution::Origin::SecondaryAttack,
                    std::nullopt, &physical) || generation != CombatHooks::CombatGeneration()) return {};
            const bool dash = data.kind == Action::Dash;
            Core::SkillAilmentModifiers mods;
            mods.hand = offHand ? Core::AttackHand::Off : Core::AttackHand::Main;
            if (melee) {
                const auto& local = stats.weaponLocal[static_cast<std::size_t>(mods.hand)];
                mods.weaponArmourBreak = local.flatArmourBreak;
                mods.weaponSunderChancePct = local.sunderChancePct;
                if (offHand) mods.offHandMace = false;
            }
            mods.nonWeaponNonMelee = herald;
            mods.projectile = projectile;
            mods.rageMeleeHit = melee;
            mods.rageSupport = melee ? skill.supportDamage.rageMeleeHit : 0.0;
            mods.twoHandMelee = stats.twoHandMelee && melee;
            mods.cannotBleed = herald || dash;
            mods.neverShock = projectile;
            mods.cannotStun = part == Part::Disk;
            mods.cannotPoison = skill.dealNoChaos;
            mods.poisonChancePct = skill.supportPoisonChancePct;
            mods.heavyStunCharges = skill.supportHeavyStunCharges;
            mods.stunBuildupMorePct = data.stunMore;
            mods.bleedMorePct = data.bleedMore;
            if (data.kind == Action::Gladiator && part == Part::Main)
                mods.crushAtRatio = Sword::PrimedThreshold(rarity, unique);
            const double ratio = damage.TotalAverage() / amount;
            mods.damageDealtPoe = dealt * ratio;
            PassiveRuntime::RecordHit({ target, roll.critical, true, &stats, generation, result.openingLife });
            if (melee) PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, generation);
            if (!herald) PassiveRuntime::RecordAttackRecovery(stats, mods.hand, physical * ratio, generation);
            const auto applied = AilmentRuntime::ApplyPlayerHitAilments(target, result.ailments, roll.critical,
                AilmentRuntime::HitKind::Attack, skill.igniteChancePct, stats.starforgeShock,
                part == Part::Gore ? 100.0 : 0.0, 0, 0, false, 0, mods, pen, true, life, generation, plan.snapshot);
            if (roll.critical) {
                if (Core::HasElementalHitDamage(damage)) CombatHooks::NotifyPlayerElementalCrit();
                MetaRuntime::ReportCrit(target, poe, false);
            }
            if (primary) RallyRuntime::OnMeleeHit(target, plan.warcry, strike);
            if (capture) {
                auto source = Sword::EchoOrigin::Capture(plan.snapshot, mods, plan.warcry,
                    pen, skill.igniteChancePct, false);
                basis->beforeTarget = result.beforeTarget;
                basis->critical = criticalBonus;
                basis->support = support;
                basis->hitScale = skill.swordHitMult * speed;
                basis->checkParry = true;
                source.basis = std::move(basis);
                if (ancestral) QueueAncestor(*echoes, portion, plan, target, roll.critical, source);
                QueueBladeEffects(target, amount * fraction, melee, plan.action, &source, roll.critical);
            } else if (!herald && !projectile && part != Part::Beam) {
                QueueBladeEffects(target, dash ? 0.0 : amount * fraction, contact, primary ? plan.action : 0);
            }
            return { true, applied.appliedHeavyStun, amount * fraction };
        }

        void ActivateBlades(Actor* actor, double amount)
        {
            if (!(amount > 0) || !std::isfinite(amount) || !actor || actor->IsDead()) return;
            const auto stats = g_engine->GetSnapshot();
            const auto generation = CombatHooks::CombatGeneration();
            if (!stats || !Ready(*stats) || stats->passiveAilments.dealOnlyFire) return;
            if (SkillExecution::DealDirectSkillDamage(actor, amount, Kind::Physical, false, false,
                false, 1.0, nullptr, nullptr, nullptr, true))
                PassiveRuntime::RecordHit({ actor, false, false, stats.get(), generation });
        }

        void BloodBurst(const Plan& plan, Point center, double loss)
        {
            const bool herald = plan.data.kind == Action::Herald;
            const auto radius = plan.Radius(herald ? plan.data.radius : plan.data.burstRadius);
            ModelEffects::Play(ModelEffects::kHeraldBlood, center, radius / ModelEffects::kModelRadius, Core::kHeraldBloodSec);
            SoundEffects::Play(Core::SoundCue::BloodBurst, center);
            struct Scope
            {
                bool previous{ g_heraldHit };
                ~Scope() { g_heraldHit = previous; }
            } scope;
            if (herald) g_heraldHit = true;
            for (const auto& t : Targets(plan.scene, center, radius))
                Hit(plan, t.get(), herald ? Part::Herald : Part::Gore, plan.data.burst, loss);
        }

        void Arc(const AfterHit& event)
        {
            const auto& plan = event.plan;
            if (!Valid(plan)) return;
            auto from = event.at;
            std::unordered_set<ID> struck;
            for (unsigned hop = 0; hop < plan.data.count + plan.data.chains; ++hop) {
                const auto candidates = Targets(plan.scene, from, ProjectileGeometry::kChainSearchRadius);
                const auto next = std::ranges::find_if(candidates, [&](const auto& t) {
                    return !struck.contains(t->GetFormID());
                });
                if (next == candidates.end()) break;
                auto* actor = next->get();
                struck.insert(actor->GetFormID());
                const auto source = hop ? from + kChest : event.at + Point{ 0, 0, 110 };
                const auto end = ProjectileGeometry::ActorAimCenter(actor);
                if (!Visible(source, end)) break;
                ProjectileRuntime::DrawArcBolt(source, end);
                BladePillarRuntime::OnLightningBeam(source, end);
                from = actor->GetPosition();
                Hit(plan, actor, Part::Bolt, plan.data.attack);
            }
            if (!struck.empty()) SoundEffects::Play(Core::SoundCue::Beam, event.at);
        }

        void Wave(const AfterHit& event)
        {
            const auto& plan = event.plan;
            const auto radius = plan.Radius(plan.data.radius);
            const auto slope = std::tan(plan.data.angle * std::numbers::pi / 360.0);
            for (const auto& t : Targets(plan.scene, event.at, radius)) {
                const auto v = t->GetPosition() - event.at;
                const auto along = v.x * event.direction.x + v.y * event.direction.y;
                const auto cross = std::abs(v.x * event.direction.y - v.y * event.direction.x);
                if (along < 0 || cross > along * slope + plan.data.width * kScale / 2) continue;
                Hit(plan, t.get(), Part::Wave, plan.data.attack);
            }
            ModelEffects::Play(ModelEffects::kBladeCut, event.at + kChest,
                radius / ModelEffects::kModelRadius, Core::kWeaponCutSec, event.direction);
            SoundEffects::Play(Core::SoundCue::BladeSwing, event.at);
        }

        void Echo(const AfterHit& event)
        {
            const auto& plan = event.plan;
            const auto generation = plan.scene.generation;
            const auto& source = event.origin;
            if (!source.stats || !source.basis || !Ready(*source.stats)) return;
            const auto& basis = *source.basis;
            const auto& stats = *source.stats;
            const auto* pen = source.penetration ? &*source.penetration : nullptr;
            const auto candidates = Targets(plan.scene, event.at, static_cast<float>(165 * plan.data.range));
            if (candidates.empty()) return;
            const auto primary = event.ancestralPrimary ? static_cast<std::size_t>(
                std::ranges::find(candidates, event.ancestralPrimary, [](const auto& t) { return t->GetFormID(); }) -
                candidates.begin()) : candidates.size();
            // The original conversion, random element and crit roll are fixed.
            // Re-evaluate even the same victim: the previous hit may have taken
            // them below the opening threshold or applied an ailment.
            bool shown = false;
            for (unsigned i = 0; i < event.count && Valid(plan); ++i) {
                const auto index = event.ancestralPrimary
                    ? Sword::AncestralEchoes::TargetIndex(i, primary, candidates.size())
                    : (i + 1) % candidates.size();
                auto* target = candidates[index].get();
                if (!plan.scene.Eligible(target)) continue;
                const auto life = PassiveRuntime::TargetLife(target, basis.conditions.NeedsOpening(basis.critical.openingPct));
                auto damage = basis.beforeTarget;
                Core::DamagePacket ailments;
                (void)ResolveTargetAilmentHit(target, damage, basis.conditions, ailments, basis.critical, &life);
                const auto from = Player::GetSingleton()->GetPosition();
                const auto to = target->GetPosition();
                const auto metres = Core::CloseCombatDistanceMetres(basis.support,
                    { from.x, from.y, from.z }, { to.x, to.y, to.z });
                basis.Finish(damage, ailments, metres, plan.data.attack,
                    basis.checkParry && Actions::Guarded(target->GetFormID(), generation, false,
                        source.modifiers.hand == Core::AttackHand::Off));
                const auto total = damage.TotalAverage();
                const auto amount = source.native ? total : Core::ConvertOffenseHit(total, stats.exileLevel, *g_pack, *g_config);
                if (!(total > 0 && amount > 0) || !std::isfinite(amount)) continue;
                const auto strongest = std::ranges::max_element(damage.byType, {}, &Core::DamageRange::Average);
                auto mods = source.modifiers;
                if (mods.crushAtRatio > 0)
                    mods.crushAtRatio = Sword::PrimedThreshold(Rarity(target), SkillExecution::IsBossOrDragon(target));
                double dealt{}, physical{};
                if (!SkillExecution::DealDirectSkillDamage(target, amount,
                        static_cast<Kind>(strongest - damage.byType.begin()), false, false, false,
                        Core::PhysicalDamageFraction(damage), &damage, pen, &stats, true, &dealt,
                        SkillExecution::Blow(source.modifiers.hand == Core::AttackHand::Off), std::nullopt, &physical) ||
                    generation != CombatHooks::CombatGeneration()) continue;
                PassiveRuntime::RecordHit({ target, event.critical, true, &stats, generation, basis.OpeningLife(life) });
                PassiveRuntime::Record(Core::PassiveCondition::MeleeHit, generation);
                const auto toPoe = source.native ? Core::MapSystem::EstimateVanillaHitPoe(1.0, stats.exileLevel, *g_pack)
                                                : total / amount;
                if (source.native) {
                    Core::DamageTypeValues factors;
                    factors.fill(toPoe);
                    Core::ScaleDamagePacket(ailments, factors);
                    mods.damageOverTimeScale = AilmentRuntime::VanillaHitDamageScale(stats.exileLevel);
                }
                mods.damageDealtPoe = dealt * toPoe;
                PassiveRuntime::RecordAttackRecovery(stats, mods.hand, physical * toPoe * mods.damageOverTimeScale, generation);
                (void)AilmentRuntime::ApplyPlayerHitAilments(target, ailments, event.critical,
                    AilmentRuntime::HitKind::Attack, source.igniteChancePct, stats.starforgeShock, 0, 0, 0,
                    false, 0, mods, pen, true, life, generation, source.stats);
                RallyRuntime::OnMeleeHit(target, source.warcry, true);
                // 메아리마다 다른 기울기로, 맞은 적까지 닿게 벤다. 소리는 한 묶음에 하나다.
                const auto reach = to - from;
                const float flat = std::max(1.0f, std::hypot(reach.x, reach.y));
                const float tilt = i % 2 ? -0.45f : 0.35f;
                ModelEffects::Play(ModelEffects::kEchoSlash, from + Point{ 0, 0, 66 }, std::clamp(flat / 100.0f, 0.9f, 1.8f),
                    Core::kEchoSlashSec, reach,
                    { reach.y / flat * std::sin(tilt), -reach.x / flat * std::sin(tilt), std::cos(tilt) });
                if (!std::exchange(shown, true)) SoundEffects::Play(Core::SoundCue::EchoStrike, to);
                QueueBladeEffects(target, amount * Core::PhysicalDamageFraction(damage), true);
            }
        }

        bool Cullable(Actor* actor, Core::MonsterRarity rarity, bool unique)
        {
            const auto maximum = actor->GetActorValueMax(RE::ActorValue::kHealth);
            const auto life = Health(actor);
            return maximum > 0 && life > 0 && life <= maximum * Sword::CullThreshold(rarity, unique);
        }

        void Dash(const Plan& plan, Point from, Point to)
        {
            const auto& data = plan.data;
            const float radius = plan.Radius(data.radius);
            const auto path = to - from;
            const auto length = path.Length();
            if (!(length > 0)) return;
            const auto direction = path / length;
            const auto center = from + path * 0.5f;
            const auto generation = plan.scene.generation;
            if (length > 40.0f) ModelEffects::Play(ModelEffects::kRendDash, center + kChest, length / 200, Core::kRendDashSec, direction);
            SoundEffects::Play(Core::SoundCue::RendDash, to);
            for (const auto& target : plan.scene.Collect(center, length * 0.5f + radius)) {
                if (!Valid(plan)) return;
                auto* actor = target.get();
                const auto delta = actor->GetPosition() - from;
                const auto at = from + direction * std::clamp(delta.Dot(direction), 0.0f, length);
                if (actor->GetPosition().GetDistance(at) > radius ||
                    !Visible(at + kChest, ProjectileGeometry::ActorAimCenter(actor))) continue;
                const auto rarity = Rarity(actor);
                const auto unique = SkillExecution::IsBossOrDragon(actor);
                // Culling checks pre-hit life. A hit that only just crossed the threshold cannot cull.
                const bool cull = Cullable(actor, rarity, unique);
                const auto id = actor->GetFormID();
                if (!Hit(plan, actor, Part::Main, data.attack).hit) continue;
                if (cull) {
                    if (!actor->IsDead()) SkillExecution::LoseLinkedLife(actor, Health(actor));
                    HitImpact::CutThrough(actor, actor->GetPosition(), direction);
                    SoundEffects::Play(Core::SoundCue::EvisFinish, actor->GetPosition());
                }
                if (!actor->IsDead()) {
                    auto it = g_state.blades.find(id);
                    if (it != g_state.blades.end() && it->second.actor == actor->GetHandle()) {
                        const double stored = it->second.stack.Release(data.windMorePct);
                        g_state.blades.erase(it);
                        ActivateBlades(actor, stored);
                        if (stored > 0) {
                            ModelEffects::Play(ModelEffects::kWindDance, actor->GetPosition(), 0.6f, Core::kWindDanceSec);
                            SoundEffects::Play(Core::SoundCue::BladeBurst, actor->GetPosition());
                        }
                    }
                }
                if (SkillExecution::IsSlain(*actor)) {
                    if (SkillExecution::WasHostileOnFirstHit(id))
                        PassiveRuntime::GainCharge(*plan.snapshot, Core::ChargeKind::Frenzy,
                            Sword::DashCharges(data, rarity, unique), generation);
                } else {
                    const auto consumed = BloodLossRuntime::Consume(actor, data.consumePct, generation);
                    const auto loss = Sword::DashLoss::From(data, consumed, actor->GetActorValueMax(RE::ActorValue::kHealth));
                    if (loss.amount > 0) g_state.losses.push_back({ actor->GetHandle(), loss, plan.snapshot,
                        Sword::DashCharges(data, rarity, unique) });
                    // 쌓인 출혈을 삼켰다
                    if (consumed > 0) {
                        ModelEffects::Play(ModelEffects::kHeraldBlood, actor->GetPosition(), 0.55f, Core::kHeraldBloodSec);
                        SoundEffects::Play(Core::SoundCue::BloodBurst, actor->GetPosition());
                    }
                }
            }
        }

        void SpawnDisks(const Plan& plan, Point origin, Point direction)
        {
            for (unsigned i = 0; i < plan.data.count; ++i) {
                const auto& disk = plan.data.disk;
                if (AttachDisk(disk.RadiusSkyrim(0) / kScale, plan.scene.generation)) continue;
                const auto yaw = (static_cast<float>(i) - (plan.data.count - 1) * 0.5f) * std::numbers::pi_v<float> / 6;
                const Point dir{ direction.x * std::cos(yaw) - direction.y * std::sin(yaw),
                    direction.x * std::sin(yaw) + direction.y * std::cos(yaw), 0 };
                Element e{ plan, origin, dir, disk };
                e.visual = ++g_state.visual;
                g_state.fields.push_back(std::move(e));
            }
        }

        // 휘두르기 한 번의 타격을 준다. 다 주지 않았으면 참이고, 나머지는 다음에 부를 때 준다.
        bool Strikes(Windup& swing, Point at)
        {
            const auto& plan = swing.plan;
            const auto direction = swing.direction;
            const bool spent = swing.spent;
            const auto& data = plan.data;
            const bool gladiator = data.kind == Action::Gladiator;
            const auto generation = plan.scene.generation;
            const auto radius = plan.Radius(15 + data.range);
            const auto targets = Targets(plan.scene, at, radius);
            const unsigned strikes = data.StrikeHits(plan.paired != 0);
            const bool opening = !swing.struck;
            if (opening) {
                swing.echoes = { plan.ancestral };
                swing.order = ++g_nextSwing;
                swing.blood = spent;
                swing.sand = spent && gladiator;
            }
            const unsigned until = swing.again > 0 ? swing.struck + 1 : strikes;
            for (unsigned i = std::exchange(swing.struck, until); i < until; ++i) {
                for (const auto& target : targets) {
                    if (!Valid(plan)) return false;
                    auto* actor = target.get();
                    if (!plan.scene.Eligible(actor)) continue;
                    const auto pos = actor->GetPosition();
                    if (!gladiator && (pos - at).Dot(direction) < -20) continue;
                    const auto id = actor->GetFormID();
                    const bool guarded = Actions::Guarded(id, generation, false);
                    const auto impact = Hit(plan, actor, Part::Main, data.attack, 0, plan.paired && i % 2,
                        &swing.echoes, data.StrikePortion(i));
                    if (!impact.hit) continue;
                    swing.sand |= gladiator && impact.stunned;
                    // A lethal native callback can have cleared the parry before we return.
                    if (guarded) Actions::Guarded(id, generation, true);
                    if (spent || guarded) {
                        swing.blood = true;
                        BloodBurst(plan, pos, 0);
                    }
                    if (!gladiator) break;
                }
            }
            // 두 번째 검은 반대쪽에서 온다.
            ModelEffects::Play(ModelEffects::kBladeCut, at + kChest, radius / ModelEffects::kModelRadius, Core::kWeaponCutSec, direction,
                { 0, 0, opening ? 1.0f : -1.0f });
            SoundEffects::Play(Core::SoundCue::BladeSwing, at);
            const bool current = Valid(plan) && swing.order == g_nextSwing.load();
            if (until < strikes) return Valid(plan);
            if (gladiator && spent) SpawnDisks(plan, at, direction);
            if (current) {
                g_state.stance = plan;
                g_state.stanceSwing = swing.order;
                g_state.stanceGrace = 0.55;
                g_state.blood = swing.blood;
                g_state.sand = swing.sand;
            }
            return false;
        }

        void Pillar(const Plan& plan, Point at)
        {
            const auto& data = plan.data;
            Element blade{ plan, at };
            auto& rules = blade.rules;
            rules.durationMs = data.duration * 1000;
            rules.chargeMs = data.chargedSeconds * 1000;
            rules.frequencyMs = data.interval * 1000;
            rules.eruptionRadius = plan.Radius(data.pillarRadius);
            rules.zapRadius = plan.Radius(data.chargedRadius);
            rules.activeLimit = Core::BladePillarRules::ActiveLimit(plan.snapshot->passiveAilments.buriedBladeLimitBonus);
            const auto isBlade = [](const Element& e) { return e.plan.data.kind == Action::Earthrend; };
            auto& fields = g_state.fields;
            if (static_cast<std::size_t>(std::ranges::count_if(fields, isBlade)) >= rules.activeLimit)
                fields.erase(std::ranges::find_if(fields, isBlade));
            blade.visual = ++g_state.visual;
            fields.push_back(blade);
            ModelEffects::Play(ModelEffects::kRendBlades, at, static_cast<float>(rules.eruptionRadius / ModelEffects::kModelRadius), Core::kRendBladesSec);
            for (const auto& target : Targets(plan.scene, at, static_cast<float>(rules.eruptionRadius)))
                Hit(plan, target.get(), Part::Pillar, data.pillarDamage);
        }

        std::vector<Point> Fissure(const Plan& plan, Point from, Point dir, bool ready)
        {
            const auto& data = plan.data;
            const float length = ready ? plan.Radius(data.readiedRadius) : static_cast<float>(data.range) * kScale;
            const auto steps = static_cast<unsigned>(std::ceil(length / 35));
            if (steps == 0 || steps > 96) return {};
            std::vector<Point> path;
            Point prev = from;
            for (unsigned i = 1; i <= steps; ++i) {
                auto point = from + dir * (length * static_cast<float>(i) / static_cast<float>(steps));
                point.z = ProjectileRuntime::GroundZ(Player::GetSingleton(), point);
                if (!Sword::Walkable(point.z, prev.z) || !Visible(prev + kChest, point + kChest)) return {};
                path.push_back(point);
                prev = point;
            }
            return path;
        }

        void Conduit(const Plan& plan, Point at)
        {
            const auto& data = plan.data;
            const auto radius = plan.Radius(data.radius);
            Element field{ plan, at };
            field.remaining = data.duration;
            field.visual = ++g_state.visual;
            g_state.fields.push_back(field);
            ProjectileRuntime::DrawSkyBolt(at, radius);
            for (const auto& t : Targets(plan.scene, at, radius)) {
                Hit(plan, t.get(), Part::Main, data.attack);
                if (plan.paired) Hit(plan, t.get(), Part::Main, data.attack, 0, true);
            }
        }

        void Earthrend(const Plan& plan, Point from, Point dir, const std::vector<Point>& path, bool ready)
        {
            const auto& data = plan.data;
            const auto radius = plan.Radius(data.pillarRadius);
            const auto length = from.GetDistance(path.back());
            for (const auto& t : Targets(plan.scene, from, length + radius)) {
                const auto pos = t->GetPosition();
                const auto nearest = from + dir * std::clamp((pos - from).Dot(dir), 0.0f, length);
                if (pos.GetDistance(nearest) <= radius)
                    Hit(plan, t.get(), Part::Main, ready ? data.readiedAttack : data.attack);
            }
            // 땅이 갈라지며 나아간 길. 경로는 35유닛보다 촘촘하므로 100유닛쯤마다 한 토막씩 비탈을 따라 놓는다.
            const auto tiles = std::max<std::size_t>(1, static_cast<std::size_t>(std::lround(length / ModelEffects::kModelRadius)));
            auto start = from;
            start.z = ProjectileRuntime::GroundZ(Player::GetSingleton(), from);
            if (!std::isfinite(start.z)) start.z = from.z;
            for (std::size_t i = 1; i <= tiles; ++i) {
                const auto end = path[path.size() * i / tiles - 1];
                const auto way = end - start;
                if (const auto reach = Core::ReachTo(way.x, way.y, way.z))
                    ModelEffects::Play(ModelEffects::kRendCrack, start, static_cast<float>(reach->length) / ModelEffects::kModelRadius,
                        Core::kRendCrackSec, way, reach->up);
                start = end;
            }
            Point last = from;
            for (const auto& p : path) {
                if (!Valid(plan)) return;
                const bool final = &p == &path.back();
                if (!final && (!ready || last.GetDistance(p) < radius || path.back().GetDistance(p) < radius / 2)) continue;
                Pillar(plan, p);
                last = p;
            }
            SoundEffects::Play(Core::SoundCue::GroundBreak, path.back());
        }

        bool Advance(Element& e, double dt)
        {
            if (!Valid(e.plan)) return false;
            const auto& data = e.plan.data;
            const auto& scene = e.plan.scene;
            const auto owner = ModelEffects::Owner::Ground;
            const auto id = 0x5357000000000000ULL | e.visual;
            if (data.kind == Action::Conduit) {
                const auto radius = e.plan.Radius(data.radius);
                ModelEffects::Hold(owner, id, ModelEffects::kStormGround, e.at, radius / ModelEffects::kModelRadius);
                if ((e.pulse -= dt) <= 0) {
                    e.pulse = 0.15;
                    for (const auto& t : Targets(scene, e.at, radius)) {
                        const bool had = AilmentRuntime::ShockDamageMultiplier(t->GetFormID()) > 1;
                        Core::AilmentInstance shock;
                        shock.remaining = std::min(0.3, e.remaining);
                        shock.magnitude = Core::ActiveRuleValues().shock.effectPercent / 100;
                        if (AilmentRuntime::ApplySpreadShock(t.get(), shock) && !had)
                            OnShock(t.get(), *e.plan.snapshot, scene.generation);
                    }
                }
                return (e.remaining -= dt) > 0;
            }
            if (data.kind == Action::Earthrend) {
                ModelEffects::Hold(owner, id, ModelEffects::kBuriedBlade, e.at, 1.0f, static_cast<float>(e.visual % 7) * 0.9f);
                const auto pulses = e.pillar.Advance(dt * 1000, e.rules);
                for (unsigned i = 0; i < pulses; ++i) {
                    const auto candidates = Targets(scene, e.at, static_cast<float>(e.rules.zapRadius));
                    unsigned fired = 0;
                    for (const auto& t : candidates) {
                        if (fired++ >= data.count) break;
                        ProjectileRuntime::DrawArcBolt(e.at + kChest, ProjectileGeometry::ActorAimCenter(t.get()));
                        Hit(e.plan, t.get(), Part::Beam, data.zapDamage);
                    }
                }
                return e.pillar.ageMs < e.rules.durationMs;
            }
            const auto pulses = e.disk.Advance(dt);
            for (unsigned i = 0; i < pulses.count; ++i) {
                const auto prev = e.at;
                auto next = prev + e.direction * static_cast<float>(e.disk.intervalMs * 0.30);
                next.z = ProjectileRuntime::GroundZ(Player::GetSingleton(), next);
                if (!Sword::Walkable(next.z, prev.z) || !Visible(prev + kChest, next + kChest)) return false;
                e.at = next;
                const auto radius = static_cast<float>(e.disk.RadiusSkyrim((pulses.first + i) * e.disk.intervalMs));
                for (const auto& t : Targets(scene, e.at, radius))
                    Hit(e.plan, t.get(), Part::Disk, e.disk.attackMultiplier);
            }
            ModelEffects::Hold(owner, id, ModelEffects::kCycloneWind, e.at,
                static_cast<float>(e.disk.RadiusSkyrim(e.disk.elapsedMs)) / ModelEffects::kModelRadius);
            return !e.disk.Expired();
        }
    }

    void Actions::Initialize(const Core::DataPack* pack, Core::StatEngine* engine, const Core::Config* config)
    {
        g_pack = pack;
        g_engine = engine;
        g_config = config;
        Reset();
    }

    void Actions::Reset() noexcept
    {
        ++g_epoch;
        if (const auto id = g_activeShock.exchange(0)) PassiveRuntime::EndGloryEffect(id);
        std::scoped_lock lock(g_deathLock);
        g_deaths.clear();
    }

    void Actions::BeginSwing(bool left, bool power, bool enginePair) noexcept
    {
        ++g_nextSwing;
        const auto action = ++g_action;
        g_swing[left][power].store(action);
        if (enginePair) g_swing[!left][power].store(action);
    }

    Core::NativeHitOrder Actions::HitOrder(bool left, bool power, bool armed, const Stats& stats)
    {
        if (!GameThread() || !Ready(stats)) return {};
        if (g_state.epoch != g_epoch.load()) return armed ? Core::NativeHitOrder::Track() : Core::NativeHitOrder{};
        const auto swing = g_swing[left][power].load();
        const bool paired = swing && swing == g_swing[!left][power].load();
        const bool triggered = g_state.shock.effect.stacks || g_state.winds.effect.stacks || g_state.echo.effect.stacks;
        // A dagger can hit before or after the sword. It contributes ailments
        // to the same engine pair, but is never allowed to trigger a sword skill.
        const bool blade = triggered && (Held(left).Valid() || (paired && Held(!left).Valid()));
        return g_state.orders[power].For(swing, left, armed || blade);
    }

    bool Actions::Strike(std::uint8_t slot, bool left, bool power, Serial revision, ID target,
        Serial generation, const Core::WarcryEmpowerment& bonus, bool parried)
    {
        if (!GameThread() || generation != CombatHooks::CombatGeneration() || g_state.epoch != g_epoch.load()) return false;
        const auto stats = g_engine->GetSnapshot();
        if (!stats || slot >= stats->slotStats.size() || !Ready(*stats)) return false;
        const auto blade = Held(left);
        const auto swing = g_swing[left][power].load();
        if (!swing || !blade.Valid()) return false;
        Plan plan{ g_state.scene, g_state.epoch, stats, slot, {}, blade.form,
            blade.PairedForm(Held(!left)), EquipmentSync::GetCurrentHandKeys(), bonus, swing, left };
        if (!Valid(plan)) return false;
        const bool boosted = SpiritRuntime::TakeAncestral(plan.Skill(), generation);
        g_state.strikes[left][power] = { std::move(plan), revision, swing, target, { boosted }, parried };
        return boosted;
    }

    void Actions::DerivedContact(Actor* target, Serial generation, double amount,
        const Core::DamagePacket& types, bool critical, bool melee, Serial revision,
        const Core::SkillAilmentModifiers* modifiers, std::shared_ptr<const Sword::EchoBasis> basis)
    {
        if (generation != CombatHooks::CombatGeneration() || !GameThread()) return;
        QueueBladeEffects(target, amount * Core::PhysicalDamageFraction(types), melee);
        if (!target || !melee || !revision || !modifiers || !basis) return;
        // Engage has one thrust. Its supplemental blade can supply the first
        // confirmed contact only if the engine hit did not get through.
        const bool left = modifiers->hand == Core::AttackHand::Main;
        auto& strike = g_state.strikes[left][false];
        if (!strike.echoes.boosted || strike.revision != revision || strike.victim != target->GetFormID() ||
            strike.swing != g_swing[left][false].load()) return;
        const auto& skill = strike.plan.Skill();
        auto source = Sword::EchoOrigin::Capture(strike.plan.snapshot, *modifiers,
            strike.plan.warcry, skill.elementalPenetration ? &skill.penetrationPct : nullptr,
            skill.igniteChancePct, false);
        source.basis = std::move(basis);
        QueueAncestor(strike.echoes, 1, strike.plan, target, critical, source);
    }

    void OnWeaponContact(Actor* target, const RE::HitData& hit, const Stats& stats, Serial generation,
        double attackDamage, double physicalBeforeMitigation, const Core::DamagePacket* types, bool critical,
        const NativeAttackRuntime::AttackLink& link, const Core::SkillAilmentModifiers& modifiers,
        const std::shared_ptr<const Stats>& snapshot, const Core::TargetAilmentHitDamage* conditions,
        const Core::TargetCriticalBonus& criticalBonus)
    {
        if (!GameThread() || generation != CombatHooks::CombatGeneration() || !target || snapshot.get() != &stats || !Ready(stats) ||
            !hit.weapon || !(attackDamage > 0) || !std::isfinite(attackDamage)) return;
        if (g_state.epoch != g_epoch.load()) return;
        using F = RE::HitData::Flag;
        const bool left = hit.flags.any(F::kLeftHand);
        const bool power = hit.flags.any(F::kPowerAttack);
        auto& strike = g_state.strikes[left][power];
        const auto swing = g_swing[left][power].load();
        const bool linked = swing && strike.swing == swing && strike.victim == target->GetFormID();
        if (!linked && !g_state.shock.effect.stacks && !g_state.winds.effect.stacks && !g_state.echo.effect.stacks) return;
        const auto blade = Held(left);
        if (!stats.AttackHandsReady(left, false) || !blade.Valid() || blade.form != hit.weapon->GetFormID() || hit.flags.any(F::kBash, F::kTimedBash,
                F::kPredictDamage, F::kExplosion) || hit.sourceRef.native_handle()) return;
        if (linked) strike.victim = 0;
        const bool owner = linked && !power && !left;
        const bool replace = owner && g_state.pairedEcho && g_state.pairedEcho->swing == swing;
        const bool canEcho = (linked && strike.echoes.boosted) || replace || g_state.echo.effect.stacks;
        const auto& order = link.hitOrder;
        if (canEcho) {
            const auto* def = linked ? g_pack->FindGem(strike.plan.Skill().gemId, 1) : nullptr;
            if ((!linked || def) && Sword::CanEcho(power, def)) {
                auto source = Sword::EchoOrigin::Capture(snapshot, modifiers, link.warcry,
                    &link.penetrationPct, linked ? strike.plan.Skill().igniteChancePct : 0.0, true);
                auto basis = std::make_shared<Sword::EchoBasis>();
                if (types) basis->beforeTarget = *types;
                else basis->beforeTarget.byType[static_cast<std::size_t>(Kind::Physical)] = { attackDamage, attackDamage };
                if (conditions) basis->conditions = *conditions;
                basis->critical = criticalBonus;
                basis->support = link.supportDamage;
                // The engine multiplied the full contact by Parried before
                // splitting it. Engage can already have consumed that mark.
                basis->checkParry = true;
                if (linked ? strike.parried : Actions::Guarded(target->GetFormID(), generation, false, left))
                    basis->hitScale = basis->ailmentScale = 1.0 / 1.5;
                source.basis = std::move(basis);
                if (linked) QueueAncestor(strike.echoes, 1, strike.plan, target, critical, source, order);
                const bool defer = !linked && !link.connected && left && !power && swing &&
                    swing == g_swing[false][false].load() && Actions::PendingPairedEngage(generation);
                const auto role = owner ? Sword::EchoRole::EngageMain :
                    defer ? Sword::EchoRole::PairedLeft : Sword::EchoRole::Ordinary;
                QueueBladeEffects(target, physicalBeforeMitigation, true, swing, &source, critical, role, order);
                return;
            }
        }
        QueueBladeEffects(target, physicalBeforeMitigation, true, swing, nullptr, false, Sword::EchoRole::Ordinary, order);
    }

    void OnShock(Actor* target, const Stats& stats, Serial generation)
    {
        if (!target || !Ready(stats) || generation != CombatHooks::CombatGeneration()) return;
        const auto now = g_engine->GetSnapshot();
        if (!now || !Ready(*now)) return;
        for (const auto& skill : now->slotStats) {
            if (skill.gemId != "gem.ShockAndAwe" || !(skill.gloryCost > 0) || !Equipped(skill)) continue;
            const auto* def = g_pack->FindGem(skill.gemId, 1);
            const auto* set = def ? def->FindStatSet(1) : nullptr;
            if (!set) continue;
            const auto gain = set->GetEffectiveStat(skill.level, "active_skill_hundred_times_generates_glory_per_shock") / 100;
            if (gain > 0) PassiveRuntime::GainGlory(*now, gain, generation, skill.gemInstanceId,
                target->GetFormID(), Core::GlorySource::Skill, &stats);
        }
    }

    void ApplyAttackBuffs(Core::SkillBuffs& buffs)
    {
        buffs.swordPhysMin = buffs.swordPhysMax = buffs.swordLightningMin = buffs.swordLightningMax = 0;
        if (!GameThread() || g_state.epoch != g_epoch.load()) return;
        const auto& shock = g_state.shock;
        const auto& wind = g_state.winds;
        if (shock.effect.stacks && Valid(shock.plan)) {
            buffs.swordLightningMin = shock.plan.data.minimum;
            buffs.swordLightningMax = shock.plan.data.maximum;
        }
        if (wind.effect.stacks && Valid(wind.plan)) {
            buffs.swordPhysMin = wind.plan.data.minimum * wind.effect.stacks;
            buffs.swordPhysMax = wind.plan.data.maximum * wind.effect.stacks;
        }
    }

    double BleedMultiplier(const Stats& stats)
    {
        if (!Ready(stats) || !stats.effectiveActiveAuraMask) return 1;
        double increase = 0;
        for (const auto& skill : stats.slotStats) {
            if (!skill.auraActive || skill.gemId != "gem.HeraldOfBlood" || !Equipped(skill)) continue;
            const auto* def = g_pack->FindGem(skill.gemId, 1);
            const auto* set = def ? def->FindStatSet(1) : nullptr;
            if (set) increase = std::max(increase, set->GetEffectiveStat(skill.level, "herald_of_blood_bleeding_effect_granted_+%"));
        }
        return 1 + increase / 100;
    }

    void Actions::Death(Actor* actor, Serial generation)
    {
        if (!actor || g_heraldHit || !g_engine || generation != CombatHooks::CombatGeneration()) return;
        const auto stats = g_engine->GetSnapshot();
        if (!stats || !Ready(*stats) || !stats->effectiveActiveAuraMask) return;
        for (std::uint8_t slot = 0; slot < stats->slotStats.size(); ++slot) {
            const auto& skill = stats->slotStats[slot];
            if (!skill.auraActive || skill.gemId != "gem.HeraldOfBlood" || !Equipped(skill)) continue;
            const auto scene = FieldScene::Current();
            if (!scene || scene->generation != generation || FieldScene::World(actor) != scene->world ||
                !SkillExecution::WasHostileOnFirstHit(actor->GetFormID()) || actor->IsSummoned() ||
                actor->IsCommandedActor() || (actor->AsActorState() && actor->AsActorState()->IsReanimated())) return;
            const auto epoch = g_epoch.load();
            const double loss = BloodLossRuntime::AtDeath(actor, generation);
            if (!(loss > 0.0) || !std::isfinite(loss)) return;
            DeathBurst event{ *scene, epoch, skill.gemInstanceId, slot, actor->GetPosition(), loss, stats };
            std::scoped_lock lock(g_deathLock);
            if (epoch == g_epoch.load()) g_deaths.push_back(std::move(event));
            return;
        }
    }

    void OnLightningBeam(const Point& from, const Point& to)
    {
        if (!GameThread() || g_state.epoch != g_epoch.load() || g_state.fields.empty()) return;
        const auto dir = to - from;
        const auto length2 = dir.x * dir.x + dir.y * dir.y;
        for (auto& e : g_state.fields) {
            if (e.plan.data.kind != Action::Earthrend || !Valid(e.plan)) continue;
            const auto delta = e.at - from;
            const auto t = length2 > 0 ? std::clamp((delta.x * dir.x + delta.y * dir.y) / length2, 0.0f, 1.0f) : 0.0f;
            const auto diff = delta - dir * t;
            if (std::abs(diff.z + 56) <= 90 &&
                diff.x * diff.x + diff.y * diff.y <= e.rules.eruptionRadius * e.rules.eruptionRadius)
                e.pillar.Charge(e.rules);
        }
    }

    std::string Actions::WhyNotReady(std::uint8_t slot, const Stats& stats)
    {
        if (!GameThread() || !Ready(stats) || slot >= stats.slotStats.size() || !FieldScene::Current() ||
            Player::GetSingleton()->IsInKillMove())
            return POE_MOD_TITLE ": 지금은 검 스킬을 쓸 수 없습니다.";
        const auto& skill = stats.slotStats[slot];
        const auto kind = Sword::ActionOf(skill.gemId);
        if (kind == Action::None || kind == Action::Herald || !Equipped(skill))
            return POE_MOD_TITLE ": 검 스킬의 사용 조건을 확인하세요.";
        const auto held = Held();
        if (!held.Valid()) return POE_MOD_TITLE ": 오른손에 검을 장착하세요.";
        const bool paired = held.PairedForm(Held(true)) != 0;
        if (!stats.AttackHandsReady(false, paired)) return POE_MOD_TITLE ": 장착한 검의 요구치를 확인하세요.";
        if (kind == Action::Gladiator && !paired) return POE_MOD_TITLE ": 양손에 한손검을 하나씩 장착하세요.";
        if (kind == Action::Shock && (!(skill.gloryCost > 0) || PassiveRuntime::GloryForSkill(skill.gemInstanceId) < skill.gloryCost))
            return POE_MOD_TITLE ": 충격과 경외의 영광이 부족합니다.";
        if ((kind == Action::Echo || kind == Action::Winds) &&
            !PassiveRuntime::ReadTotemResources(CombatHooks::CombatGeneration()).frenzy)
            return POE_MOD_TITLE ": 격분 충전이 필요합니다.";
        if (Melee(kind) && !MayMove(true)) return POE_MOD_TITLE ": 지상에서 검을 꺼내고 사용하세요.";
        if (Attacks(kind) && g_state.recovery > 0) return POE_MOD_TITLE ": 진행 중인 검 공격이 끝나면 다시 사용하세요.";
        return {};
    }

    std::string Actions::Use(std::uint8_t slot, const Stats& stats, const Point& origin, const Point& dir)
    {
        if (auto why = Actions::WhyNotReady(slot, stats); !why.empty()) return why;
        const auto current = g_engine->GetSnapshot();
        const auto prepared = ReadPlan(current, slot);
        if (!prepared || current.get() != &stats || g_state.epoch != g_epoch.load() || g_state.scene != prepared->scene)
            return POE_MOD_TITLE ": 검 스킬의 준비 상태가 바뀌었습니다.";
        auto plan = *prepared;
        const auto generation = plan.scene.generation;
        const auto& data = plan.data;
        const auto kind = data.kind;
        auto* player = Player::GetSingleton();
        const auto at = player->GetPosition();
        const auto direction = Facing(dir);
        const bool readied = g_state.stance && Valid(*g_state.stance) && g_state.stanceSwing == g_nextSwing.load() &&
            (player->IsBlocking() || g_state.stanceGrace > 0);
        if (kind == Action::Shock) {
            if (plan.Skill().gloryCost != data.glory ||
                !PassiveRuntime::SpendGlory(stats, plan.Instance(), generation, true))
                return POE_MOD_TITLE ": 충격과 경외의 영광이 부족합니다.";
            const auto old = g_activeShock.exchange(plan.Instance());
            if (old && old != plan.Instance()) PassiveRuntime::EndGloryEffect(old);
            g_state.shock.plan = plan;
            g_state.shock.effect.Activate(data, 0);
            g_state.bolts = {};
            SkillMotion::Play(Core::SkillMotion::Raise, 1.0);
            ModelEffects::PlayOnPlayer(ModelEffects::kShockAwe, ModelEffects::ChestHeight(*player), player->GetScale(), Core::kShockAweSec);
            SoundEffects::Play(Core::SoundCue::ShockAwe, at);
            return {};
        }
        if (kind == Action::Winds || kind == Action::Echo) {
            const auto charges = PassiveRuntime::ConsumeSwordFrenzy(stats, generation);
            if (!charges) return POE_MOD_TITLE ": 격분 충전이 필요합니다.";
            auto& buff = kind == Action::Winds ? g_state.winds : g_state.echo;
            if (buff.plan.Instance() != plan.Instance() || !Valid(buff.plan)) buff = {};
            buff.plan = plan;
            buff.effect.Activate(data, charges);
            SkillMotion::Play(Core::SkillMotion::Gird, 0.8);
            if (kind == Action::Winds) g_state.stance.reset();
            if (kind == Action::Winds) {
                ModelEffects::Play(ModelEffects::kTailwind, at, 1.1f, Core::kTailwindSec, direction);
                SoundEffects::Play(Core::SoundCue::Tailwind, at);
            } else {
                ModelEffects::PlayOnPlayer(ModelEffects::kEchoSlash, 66.0f, 0.9f, Core::kEchoSlashSec, direction);
                SoundEffects::Play(Core::SoundCue::EchoStrike, at);
            }
            return {};
        }
        if (!(stats.grantedAttackBase.TotalAverage() > 0))
            return POE_MOD_TITLE ": 검의 공격 피해를 확인할 수 없습니다.";
        std::vector<Point> path;
        std::optional<Point> destination;
        if (kind == Action::Earthrend) {
            path = Fissure(plan, at, direction, readied);
            if (path.empty()) return POE_MOD_TITLE ": 검을 솟구치게 할 지면이 없습니다.";
        }
        if (kind == Action::Dash) {
            const auto full = static_cast<float>(data.range) * kScale;
            auto travel = full;
            Point aim{};
            if (ProjectileRuntime::FindTotemGround(origin, dir, full, aim)) {
                const float projected = (aim - at).Dot(direction);
                if (projected > 0) travel = std::clamp(projected, ProjectileGeometry::kShortestDash, full);
            }
            // 겨눈 자리에 적이 서 있거나 벽이 있으면 그 앞의 빈 자리로, 그것도 없으면 적을 베며 지나 끝까지 간다.
            destination = Reach(at, direction, travel);
            if (!destination && travel < full) destination = Reach(at, direction, full);
            if (!destination) return POE_MOD_TITLE ": 질주 경로나 착지할 지면이 안전하지 않습니다.";
        } else if (kind == Action::Bloodied) {
            // Preserve the stationary strike if a short lunge is obstructed.
            destination = Route(at, direction, static_cast<float>(data.range) * kScale);
        }
        if (!Valid(plan) || (Melee(kind) && !MayMove(true))) return POE_MOD_TITLE ": 검 스킬이 취소되었습니다.";
        InterruptSequence(generation);
        if (kind != Action::Dash) g_state.stance.reset();
        plan.warcry = WarcryRuntime::TakeAttack(Melee(kind), generation);
        plan.action = ++g_action;
        g_state.recovery = UseSeconds(plan);
        // 피해는 날이 닿는 때 준다. 다음에 쓸 때까지의 시간보다 짧게 끝나야 이어서 쓸 때 동작이 처음으로 튀지 않는다.
        double contact = 0.0, again = 0.0;
        if (kind == Action::Dash) {
            const double length = std::clamp(g_state.recovery * 1.2, 0.5, 0.95);
            SkillMotion::Play(Core::SkillMotion::Rend, length);
            contact = Core::ContactSec(length, Core::kRendContact);
        } else if (kind == Action::Bloodied) {
            const double length = std::clamp(g_state.recovery * 0.9, 0.4, 0.85);
            SkillMotion::Play(Core::SkillMotion::Swing, length);
            contact = Core::ContactSec(length, Core::kSwingContact);
            // 휘두르면서 앞으로 디딘다. 타격은 그때 서 있는 자리에서 낸다.
            if (destination) SkillMotion::Glide(*destination, contact * 0.9);
        } else if (kind == Action::Gladiator) {
            const double length = std::clamp(g_state.recovery, 0.5, 1.1);
            SkillMotion::Play(Core::SkillMotion::Twin, length);
            contact = Core::ContactSec(length, Core::kTwinContact);
            again = std::min(Core::ContactSec(length, Core::kTwinSecond), g_state.recovery * 0.8) - std::min(contact, g_state.recovery * 0.8);
        } else if (kind == Action::Earthrend) {
            const double length = std::clamp(g_state.recovery * 0.9, 0.5, 0.95);
            SkillMotion::Play(Core::SkillMotion::Rise, length);
            contact = Core::ContactSec(length, Core::kRiseContact);
        } else if (kind == Action::Conduit) {
            constexpr double kRaiseSeconds = 0.9;
            SkillMotion::Play(Core::SkillMotion::Raise, kRaiseSeconds, Core::kRaiseRising);
            contact = Core::ContactSec(kRaiseSeconds, Core::kRaiseContact, Core::kRaiseRising);  // 검을 하늘로 치켜든 순간 번개가 떨어진다
        }
        contact = std::min(contact, g_state.recovery * 0.8);  // 다음 공격이 이 타격을 밀어내기 전에 맞는다
        SkillMotion::Face(direction);
        if (kind == Action::Dash) {
            // 웅크려 날을 당긴 뒤에 튀어 나가고, 다 나아간 자리에서 벤다. 누르는 순간 옮기면 휘두르는 자세로 미끄러진다.
            const double lunge = contact * Core::kRendLunge / Core::kRendContact;
            g_state.windup = Windup{ .plan = plan, .at = at, .direction = direction, .path = { at, *destination }, .wait = contact,
                .lunge = lunge, .dash = contact - lunge };
        } else if (kind == Action::Bloodied || kind == Action::Gladiator) {
            plan.avatarFire = RallyRuntime::AncestralActive(generation);
            plan.ancestral = SpiritRuntime::TakeAncestral(plan.Skill(), generation);
            if (plan.ancestral && kind == Action::Gladiator)
                plan.data.disk.areaMultiplier = plan.Skill().ancestralAreaOfEffectMod;
            const bool spent = PassiveRuntime::ConsumeRainFrenzy(stats, generation);
            g_state.windup = Windup{ .plan = plan, .at = player->GetPosition(), .direction = direction, .spent = spent, .wait = contact, .again = again };
        } else if (kind == Action::Conduit) {
            g_state.windup = Windup{ .plan = plan, .at = at, .direction = direction, .wait = contact };
        } else if (kind == Action::Earthrend) {
            g_state.windup = Windup{ .plan = plan, .at = at, .direction = direction, .path = std::move(path), .readied = readied, .wait = contact };
        }
        return {};
    }

    void Actions::Tick(double dt)
    {
        g_thread.store(REX::W32::GetCurrentThreadId());
        const auto epoch = g_epoch.load();
        const auto scene = FieldScene::Current();
        if (!scene || g_state.epoch != epoch || g_state.scene != scene) {
            EndShock();
            g_state = {};
            if (!scene) return;
            g_state.epoch = epoch;
            g_state.scene = *scene;
        }
        auto& s = g_state;
        auto* player = Player::GetSingleton();
        s.recovery = std::max(0.0, s.recovery - dt);
        if (s.windup && s.windup->lunge > 0.0 && (s.windup->lunge -= dt) <= 0.0 && Valid(s.windup->plan) && MayMove(true)) {
            SkillMotion::Glide(s.windup->path.back(), s.windup->dash, 0.0f, Core::Pace::Surge);
            BodyLook::Wear(player, BodyLook::Look::BladeDash, static_cast<float>(s.windup->dash));
        }
        if (s.windup && (s.windup->wait -= dt) <= 0.0) {
            // 타격이 다른 공격을 부를 수 있으니 먼저 비운다.
            auto swing = std::move(*s.windup);
            s.windup.reset();
            if (Valid(swing.plan) && !player->IsDead()) {
                if (swing.plan.data.kind == Action::Conduit) Conduit(swing.plan, swing.at);
                else if (swing.plan.data.kind == Action::Dash) {
                    // 경직이나 벽 때문에 다 나아가지 못했으면 지나온 데까지만 벤다.
                    SkillMotion::Arrive();
                    const auto from = swing.path.front(), whole = swing.path.back() - from;
                    const float length = whole.Length();
                    if (length > 0) Dash(swing.plan, from, from + whole / length *
                        std::clamp((player->GetPosition() - from).Dot(whole / length), 1.0f, length));
                }
                else if (swing.plan.data.kind == Action::Earthrend) Earthrend(swing.plan, swing.at, swing.direction, swing.path, swing.readied);
                else if (Strikes(swing, player->GetPosition()) && !s.windup) {
                    swing.wait += std::exchange(swing.again, 0.0);
                    s.windup = std::move(swing);
                }
            }
        }
        if (s.stance) {
            s.stanceGrace -= dt;
            if (s.stanceSwing != g_nextSwing.load() || !Valid(*s.stance) ||
                (s.stanceGrace <= 0 && !player->IsBlocking())) s.stance.reset();
            else if (player->IsBlocking()) {
                using SkillCues::Body;
                if (s.sand) SkillCues::Wear(Body::Stance, ModelEffects::kSandDisc, 0.0f, 0.7f);
                else if (!s.blood) SkillCues::Wear(Body::Stance, ModelEffects::kStanceRing);
                if (s.blood) SkillCues::Wear(Body::StanceBlood, ModelEffects::kStanceRingBlood);
            }
        }
        if (s.shock.effect.stacks) {
            if (!s.shock.effect.Advance(dt) || !Valid(s.shock.plan)) EndShock();
            else s.bolts.Advance(dt, s.shock.plan.data.cooldown);
        }
        for (auto* buff : { &s.winds, &s.echo })
            if (buff->effect.stacks && (!buff->effect.Advance(dt) || !Valid(buff->plan))) *buff = {};

        std::vector<DeathBurst> deaths;
        {
            std::scoped_lock lock(g_deathLock);
            deaths.swap(g_deaths);
        }
        std::vector<AfterHit> work;
        work.swap(s.pending);
        // Failed payment, miss, promotion or a replacement swing: use the
        // actual off-hand contact once when the main-hand reservation closes.
        if (s.pairedEcho && (s.pairedEcho->swing != g_swing[false][false].load() ||
            !PendingPairedEngage(s.scene.generation))) {
            work.push_back(std::move(s.pairedEcho->fallback));
            s.pairedEcho.reset();
        }
        for (const auto& death : deaths) {
            if (death.epoch != epoch || death.scene != scene) continue;
            const auto plan = ReadPlan(death.stats, death.slot);
            if (plan && plan->Instance() == death.instance) BloodBurst(*plan, death.at, death.loss);
        }
        for (auto& event : work) {
            if (!Valid(event.plan)) continue;
            if (!event.order.Ready()) {
                s.pending.push_back(std::move(event));
                continue;
            }
            if (event.plan.data.kind == Action::Shock) Arc(event);
            else if (event.plan.data.kind == Action::Winds) Wave(event);
            else if (event.plan.data.kind == Action::Echo) Echo(event);
        }
        // A damage callback may queue another attack. Remove expired blades first.
        std::vector<std::pair<RE::ActorHandle, double>> releases;
        for (auto it = s.blades.begin(); it != s.blades.end();) {
            auto& entry = it->second;
            const auto actor = entry.actor.get();
            if (!actor || actor->IsDead() || actor->GetFormID() != it->first) {
                it = s.blades.erase(it);
                continue;
            }
            const double amount = entry.stack.Advance(dt);
            if (amount > 0) releases.emplace_back(entry.actor, amount);
            if (entry.stack.remaining <= 0) it = s.blades.erase(it);
            else ++it;
        }
        for (const auto& [handle, amount] : releases) {
            const auto actor = handle.get();
            if (g_epoch.load() == epoch && scene->Eligible(actor.get())) ActivateBlades(actor.get(), amount);
        }
        std::vector<Loss> losses;
        losses.swap(s.losses);
        for (auto& item : losses) {
            const auto actor = item.actor.get();
            if (!actor || g_epoch.load() != epoch || !scene->Eligible(actor.get())) continue;
            SkillExecution::LoseLinkedLife(actor.get(), item.loss.Advance(dt));
            if (g_epoch.load() != epoch || scene->generation != CombatHooks::CombatGeneration()) continue;
            if (SkillExecution::IsSlain(*actor)) {
                if (SkillExecution::WasHostileOnFirstHit(actor->GetFormID()))
                    PassiveRuntime::GainCharge(*item.stats, Core::ChargeKind::Frenzy, item.charges, scene->generation);
            } else if (item.loss.remaining > 0) s.losses.push_back(item);
        }
        std::vector<Element> fields;
        fields.swap(s.fields);
        for (auto& e : fields) {
            if (Advance(e, dt)) s.fields.push_back(std::move(e));
        }
        // Only scan for cull markers while a valid sword dash is equipped.
        if ((s.highlight -= dt) <= 0) {
            s.highlight = 0.25;
            const auto stats = g_engine->GetSnapshot();
            if (!stats || !Ready(*stats)) return;
            for (const auto& skill : stats->slotStats) {
                if (skill.gemId != "gem.RendingDash" || !Equipped(skill) || !Held().Valid()) continue;
                const auto* def = g_pack->FindGem(skill.gemId, 1);
                const auto* set = def ? def->FindStatSet(1) : nullptr;
                if (!set) break;
                const auto range = static_cast<float>(set->GetEffectiveStat(skill.level, "base_melee_dash_range")) * kScale;
                for (const auto& actor : scene->Collect(player->GetPosition(), range)) {
                    if (Cullable(actor.get(), Rarity(actor.get()), SkillExecution::IsBossOrDragon(actor.get())) &&
                        Visible(player->GetPosition() + kChest, ProjectileGeometry::ActorAimCenter(actor.get())))
                        SkillCues::Mark(SkillCues::Sign::Cull, *actor);
                }
                break;
            }
        }
    }
}
