#include "PCH.h"
#include "runtime/RallyRuntime.h"
#include "runtime/PassiveRuntime.h"
#include "core/AttackLungeHold.h"
#include "core/ChannelResume.h"
#include "core/CycloneShow.h"
#include "core/CycloneSpin.h"
#include "core/InputAssignment.h"
#include "runtime/MetaRuntime.h"
#include "runtime/CycloneRuntime.h"
#include "runtime/DaggerSkillRuntime.h"
#include "runtime/Addresses.h"
#include "runtime/AilmentRuntime.h"
#include "runtime/CameraShake.h"
#include "runtime/CycloneClip.h"
#include "runtime/MeleeProbe.h"
#include "runtime/NativeAttackRuntime.h"
#include "runtime/CombatHooks.h"
#include "runtime/EquipmentSync.h"
#include "runtime/FormIds.h"
#include "runtime/HeadTracking.h"
#include "runtime/MapDeviceRuntime.h"
#include "runtime/ModelEffects.h"
#include "runtime/ProjectileRuntime.h"
#include "runtime/SaveLoad.h"
#include "runtime/SkillExecution.h"
#include "runtime/SoundEffects.h"
#include "runtime/WarcryRuntime.h"
#include "runtime/SkillMotion.h"
#include "runtime/SwordSkillRuntime.h"
#include "runtime/SkillCombo.h"

#include <random>

namespace SkyrimPoE::Runtime
{
    AilmentRuntime::SpellHit RollSpellHit(const Core::TriggeredSpellCast& cast,
        double damageRoll01, double critRoll01, double damageMultiplier,
        Core::TargetAilmentHitDamage& targetHit) noexcept;
    std::size_t ExecuteSpellNova(const RE::NiPoint3& origin, float radius, const AilmentRuntime::SpellHit& hit,
        RE::FormID vfxId, Core::DamageType dominantType, const Core::TargetAilmentHitDamage& targetHit);

    namespace
    {
        using Clock = std::chrono::steady_clock;

        constexpr auto kOarActorValue = RE::ActorValue::kVariable09;
        constexpr auto kFrenzyPlugin = "BerserkerFrenzy.esp"sv;
        constexpr RE::FormID kFrenzyEffectLocalId = 0x800;
        constexpr auto kAcheronPlugin = "Acheron.esm"sv;
        constexpr RE::FormID kDefeatedKeywordLocalId = 0x801;  // AcheronDefeated
        constexpr auto kYieldCheckInterval = std::chrono::milliseconds(100);
        constexpr auto kInputTimeout = std::chrono::milliseconds(500);
        constexpr float kCycloneBaseRadius = 150.0f;
        constexpr float kNovaBaseRadius = 220.0f;

        Core::CommandQueue* g_queue = nullptr;
        Core::StatEngine* g_statEngine = nullptr;
        Core::SkillSystem* g_skillSystem = nullptr;
        const Core::DataPack* g_dataPack = nullptr;
        const Core::Config* g_config = nullptr;
        bool g_installed = false;

        std::mutex g_mutex;
        Core::CycloneStateMachine g_machine;
        Core::AttackLungeHold g_lunge;
        Core::ChannelResume g_resume;

        // 결정 54: 오른손/왼손 공격 버튼 상태를 분리 추적해 다른 입력(예: 우클릭 강타)을 오가로채지 않는다.
        enum class HeldHand : std::uint8_t
        {
            None = 0,
            Right = 1,
            Left = 2
        };
        bool g_rightHeld = false;
        bool g_leftHeld = false;
        bool g_autoTestHeld = false;
        std::atomic_bool g_autoTestLunge{ false };
        std::atomic_bool g_autoTestNoResume{ false };
        std::optional<Core::DamageType> g_autoTestElement;
        float g_rightHeldSec = 0.0f;  // 누르고 있는 동안에만 맞는 값이다
        float g_leftHeldSec = 0.0f;
        const RE::Setting* g_powerAttackDelay = nullptr;  // fInitialPowerAttackDelay
        HeldHand g_lastPressedHand = HeldHand::None;
        Clock::time_point g_lastRightPressedAt{};
        Clock::time_point g_lastLeftPressedAt{};

        // 경량 텔레메트리 카운터(자동 시험 및 진단용, relaxed 원자 증가)
        std::atomic<std::uint64_t> g_telAreaHitTicks{ 0 };
        std::atomic<std::uint64_t> g_telDealDamageHits{ 0 };
        std::atomic<std::uint64_t> g_telCritHits{ 0 };
        std::atomic<std::uint64_t> g_telCocTriggers{ 0 };
        std::atomic<std::uint64_t> g_telCocExecutions{ 0 };
        std::atomic<std::uint64_t> g_telCocTargetsHit{ 0 };
        std::atomic<std::uint64_t> g_telStaggersSwallowed{ 0 };
        std::atomic<std::uint64_t> g_telStaggersAborted{ 0 };
        std::atomic<std::uint64_t> g_telResumed{ 0 };
        std::atomic<std::uint64_t> g_telStaminaWaived{ 0 };
        std::atomic<std::uint64_t> g_telMenuStops{ 0 };
        std::atomic<double> g_telHealthDealt{ 0.0 };

        // 프렌지 양보 캐시(결정 63): 주 갱신 스레드에서만 갱신, NotifyAnimationGraphHook은 lock-free atomic 읽기만 수행
        RE::EffectSetting* g_frenzyEffect = nullptr;
        RE::BGSKeyword* g_defeatedKeyword = nullptr;  // Acheron이 쓰러뜨린 액터에 붙이는 키워드(결정 538)
        std::atomic_bool g_yieldingToFrenzy{ false };
        Clock::time_point g_lastYieldCheck{};

        // 시각 정리 지연 플래그(비활성 상태일 때만 주 갱신 스레드에서 OAR 0 + NPC 회전 복원을 안전하게 처리)
        std::atomic_bool g_needVisualCleanup{ false };

        // NPC 스켈레톤 노드 회전 상태(프로토타입 2 검증 방식, 재시도 포함)
        bool g_spinActive = false;
        bool g_spinRestorePending = false;
        Core::CycloneSpin g_spin;
        RE::NiMatrix3 g_spinBase{};
        RE::NiMatrix3 g_spinApplied{};
        // C-13: 채널링 시작 시점 오른손 무기 FormID 기억(같은 종류 다른 무기로 교체 시 즉시 중단)
        RE::FormID g_activeRightWeaponId = 0;

        thread_local bool t_sendingGraphEvent = false;
        thread_local std::mt19937 t_rng{ std::random_device{}() };

        struct SendingScope
        {
            SendingScope() noexcept { t_sendingGraphEvent = true; }
            ~SendingScope() noexcept { t_sendingGraphEvent = false; }
        };

        void SetOarGate(RE::PlayerCharacter* player, float value)
        {
            HeadTracking::Suppress(player, value > 0.0f);  // 비튼 자세에서 머리만 앞을 보면 목이 꺾인다
            if (!player) {
                return;
            }
            if (auto* av = player->AsActorValueOwner()) {
                av->SetActorValue(kOarActorValue, value);
            }
        }

        RE::NiAVObject* FindSpinNode(RE::PlayerCharacter* player)
        {
            static const RE::BSFixedString kNpcNode{ "NPC" };
            auto* root = player ? player->Get3D(false) : nullptr;
            return root ? root->GetObjectByName(kNpcNode) : nullptr;
        }

        RE::NiMatrix3 RotationAboutZ(float angle) noexcept
        {
            const float c = std::cos(angle);
            const float s = std::sin(angle);
            RE::NiMatrix3 m{};
            m.entry[0][0] = c;
            m.entry[0][1] = -s;
            m.entry[1][0] = s;
            m.entry[1][1] = c;
            m.entry[2][2] = 1.0f;
            return m;
        }

        RE::NiMatrix3 MultiplyMat3(const RE::NiMatrix3& a, const RE::NiMatrix3& b) noexcept
        {
            RE::NiMatrix3 out{};
            for (int r = 0; r < 3; ++r) {
                for (int col = 0; col < 3; ++col) {
                    out.entry[r][col] =
                        a.entry[r][0] * b.entry[0][col] +
                        a.entry[r][1] * b.entry[1][col] +
                        a.entry[r][2] * b.entry[2][col];
                }
            }
            return out;
        }

        float MaxMatrixDiff(const RE::NiMatrix3& a, const RE::NiMatrix3& b) noexcept
        {
            float worst = 0.0f;
            for (int r = 0; r < 3; ++r) {
                for (int col = 0; col < 3; ++col) {
                    worst = std::max(worst, std::abs(a.entry[r][col] - b.entry[r][col]));
                }
            }
            return worst;
        }

        // 회오리바람이 도는 동안 화면에 보이는 것. 주 갱신에서만 쓴다.
        struct CycloneView
        {
            Core::BladeSweep sweep;
            Core::CycloneStance stance{};
            std::optional<Core::DamageType> element;
            float scale{};  // 피해 반경 / 모델 반경. 0이면 보이지 않는다
            std::array<Core::TipPath, 2> paths;                  // 칼끝이 지나온 길. 발밑에서 잰 월드 방향이라 걸어도 몸을 따라온다
            std::array<std::optional<Core::TrailRing>, 2> rings;  // 그 길에 마지막으로 맞춘 원
            bool fading{};
        };
        CycloneView g_view;
        constexpr double kPoseBlendSec = 0.15;  // assets/oar의 blendTimeOnInterrupt

        void DropCycloneModels()
        {
            constexpr std::uint64_t kModels = 3;  // 바람, 그리고 칼 둘의 궤적(ShowTrails의 번호)
            for (std::uint64_t id = 0; id < kModels; ++id) ModelEffects::Drop(ModelEffects::Owner::Cyclone, id);
        }

        // 프로토타입 2 검증: 1인칭 전환·3D 재로드 직후 FindSpinNode가 null이면 g_spinRestorePending을 남겨 다음 틱에 재시도한다.
        void TryRestoreSpinNode(RE::PlayerCharacter* player)
        {
            if (!g_spinActive && !g_spinRestorePending) {
                return;
            }
            g_spinActive = false;
            g_spin.Reset();
            CycloneClip::Release();
            if (g_view.scale > 0.0f) DropCycloneModels();
            g_view = {};
            auto* node = FindSpinNode(player);
            if (!node) {
                g_spinRestorePending = true;
                return;
            }
            if (MaxMatrixDiff(node->local.rotate, g_spinApplied) <= 1e-3f) {
                node->local.rotate = g_spinBase;
            }
            g_spinRestorePending = false;
        }

        void ApplySpin(RE::PlayerCharacter* player)
        {
            if (!g_spinActive) {
                return;
            }
            if (auto* node = FindSpinNode(player)) {
                // 프로토타입 2 검증 곱셈 순서: RotationAboutZ * base (월드 수직축 기준 회전)
                g_spinApplied = MultiplyMat3(RotationAboutZ(static_cast<float>(g_spin.Angle())), g_spinBase);
                node->local.rotate = g_spinApplied;
                CycloneClip::Follow(g_spin.Angle());
            }
        }

        [[nodiscard]] Core::CycloneStance StanceOf(RE::PlayerCharacter* player)
        {
            const auto weaponIn = [&](bool left) {
                auto* form = player->GetEquippedObject(left);
                return form ? form->As<RE::TESObjectWEAP>() : nullptr;
            };
            const auto* right = weaponIn(false);
            if (right && right->IsTwoHandedSword()) return Core::CycloneStance::Greatsword;
            if (right && right->IsTwoHandedAxe()) return Core::CycloneStance::Heavy;
            const auto* left = weaponIn(true);
            return left && left->IsMelee() ? Core::CycloneStance::Dual : Core::CycloneStance::OneHand;
        }

        // 원소 궤적은 강철 궤적을 대신한다. 둘을 겹치면 흰빛에 색이 묻힌다.
        [[nodiscard]] const ModelEffects::TrailModel& TrailModelOf(std::optional<Core::DamageType> element)
        {
            switch (element.value_or(Core::DamageType::Physical)) {
            case Core::DamageType::Fire: return ModelEffects::kCycloneFire;
            case Core::DamageType::Cold: return ModelEffects::kCycloneCold;
            case Core::DamageType::Lightning: return ModelEffects::kCycloneLightning;
            default: return ModelEffects::kCycloneSteel;
            }
        }

        // 게임 안의 칼에서 읽은 칼끝.
        // 노드는 지난 갱신의 자리지만 몸도 그때의 것이라, 몸을 기준으로 재면 회전에 뒤처지지 않는다.
        [[nodiscard]] Core::BladeTip TipOf(RE::PlayerCharacter& player, bool left)
        {
            static const RE::BSFixedString kRightHand{ "WEAPON" };
            static const RE::BSFixedString kLeftHand{ "SHIELD" };
            auto* root = player.Get3D(false);
            const auto* blade = root ? root->GetObjectByName(left ? kLeftHand : kRightHand) : nullptr;
            const auto* body = FindSpinNode(&player);
            if (!blade || !body || !(body->world.scale > 0.0f) || !(blade->world.scale > 0.0f)) return Core::BladeTipsOf(g_view.stance)[left];
            const auto along = blade->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            const auto& bound = blade->worldBound;
            const auto length = static_cast<float>(Core::MeasuredBladeLength((bound.center - blade->world.translate).Dot(along) / blade->world.scale,
                bound.radius / blade->world.scale, g_view.stance));
            const auto tip = blade->world.translate + along * (length * blade->world.scale) - body->world.translate;
            const auto still = g_spinBase * (body->world.rotate.Transpose() * tip) / body->world.scale;  // 돌기 전 몸의 좌표
            static std::array<float, 2> told{};
            if (std::abs(told[left] - length) > 1.0f) {  // 무기를 바꿔 들었을 때만 적는다
                told[left] = length;
                SKSE::log::info("CycloneRuntime: {} blade is {:.0f} long.", left ? "left" : "right", length);
            }
            return Core::TipAt(still.x, still.y, still.z);
        }

        // 칼끝이 지나온 길을 갱신마다 잇는다.
        void FollowTips(RE::PlayerCharacter& player)
        {
            for (std::size_t blade = 0; blade < Core::BladeCount(g_view.stance); ++blade) {
                g_view.paths[blade].Add(Core::TipPoint(g_spin.Angle(), player.GetAngleZ(), TipOf(player, blade == 1), player.GetScale()));
                if (const auto ring = g_view.paths[blade].Ring()) g_view.rings[blade] = ring;
            }
        }

        // 칼마다 궤적을 놓는다. 칼끝이 지나간 길에 남기고, 피해 범위는 발밑의 바람이 보여 준다.
        // 몸이 없는 1인칭에서는 궤적도 피해 범위에 맞춰 눕힌다.
        void ShowTrails(RE::PlayerCharacter& player, bool fading)
        {
            const auto& model = TrailModelOf(g_view.element);
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto show = [&](std::size_t blade, const char* shape, const Core::TrailPoint& at, double scale, double yaw, const Core::FloorNormal& up) {
                const RE::NiPoint3 offset{ static_cast<float>(at.x), static_cast<float>(at.y), static_cast<float>(at.z) };
                ModelEffects::Hold(ModelEffects::Owner::Cyclone, 1 + blade, shape, player.GetPosition() + offset, static_cast<float>(scale), static_cast<float>(yaw), up);
            };
            for (std::size_t blade = 0; blade < Core::BladeCount(g_view.stance); ++blade) {
                if (camera && camera->IsInFirstPerson()) {
                    show(blade, fading ? model.lowEnding : model.lowTurning, { .z = Core::kFirstPersonTrailHeight * player.GetScale() }, g_view.scale,
                        Core::TrailYaw(g_spin.Angle(), player.GetAngleZ(), Core::BladeTipsOf(g_view.stance)[blade]), {});
                } else if (const auto& ring = g_view.rings[blade]) {
                    show(blade, fading ? model.ending : model.turning, ring->center, ring->radius / ModelEffects::kModelRadius, ring->yaw, ring->up);
                }
            }
        }

        // 돌고 있는 동안 갱신마다 부른다. fading이면 한 번짜리로 바꿔 몸과 함께 돌며 사라지게 한다.
        void ShowCyclone(RE::PlayerCharacter* player, bool fading)
        {
            if (!(g_view.scale > 0.0f)) return;
            if (fading && !g_view.fading) {
                DropCycloneModels();
                g_view.fading = true;
            }
            ModelEffects::Hold(ModelEffects::Owner::Cyclone, 0, fading ? ModelEffects::kCycloneWindEnd : ModelEffects::kCycloneWind,
                player->GetPosition(), g_view.scale);
            // 자세를 풀며 칼을 거두는 동안에는 허공에 남은 궤적이 제자리에서 옅어진다.
            if (!g_spin.Settling() || g_spin.Remaining() > kPoseBlendSec) FollowTips(*player);
            if (g_view.sweep.TrailVisible()) ShowTrails(*player, fading);
            if (fading) return;
            const auto ear = player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ModelEffects::ChestHeight(*player) };
            SoundEffects::Hold(Core::SoundCue::CycloneLoop, ear);
            if (g_view.element) {
                const auto first = static_cast<std::size_t>(Core::SoundCue::CycloneFire);
                const auto offset = static_cast<std::size_t>(*g_view.element) - static_cast<std::size_t>(Core::DamageType::Fire);
                SoundEffects::Hold(static_cast<Core::SoundCue>(first + offset), ear);
            }
        }

        // 채널링이 끝난 뒤 몸이 원래 방향으로 돌아올 때까지 회전을 줄인다. 자세는 멈추기 직전에 풀어 함께 끝나게 한다.
        void RunSpinDown(RE::PlayerCharacter* player, double deltaSec)
        {
            if (!g_spin.Settling()) {
                return;
            }
            const bool rested = g_spin.Advance(deltaSec);
            if (rested || g_spin.Remaining() <= kPoseBlendSec) {
                SetOarGate(player, 0.0f);
            }
            if (rested) {
                // 사라지는 중인 연출은 남은 시간만큼 스스로 이어진다. 바로 끊긴 회전의 것은 아래에서 지운다.
                if (g_view.fading) g_view = {};
                TryRestoreSpinNode(player);
            } else {
                ApplySpin(player);
                ShowCyclone(player, g_spin.Remaining() <= Core::kCycloneFadeSec);
            }
        }

        [[nodiscard]] bool IsPlayerAllowedForCyclone(RE::PlayerCharacter* player)
        {
            if (!player || !player->Is3DLoaded() || player->IsDead()) {
                return false;
            }
            // 결정 99: 막기 중 금지
            if (player->IsBlocking()) {
                return false;
            }
            const auto* state = player->AsActorState();
            if (!state) {
                return false;
            }
            if (!state->IsWeaponDrawn() || state->IsSwimming() || state->IsBleedingOut() || state->IsStaggered()) {
                return false;
            }
            if (state->GetSitSleepState() != RE::SIT_SLEEP_STATE::kNormal) {
                return false;
            }
            if (player->IsOnMount() || player->IsInKillMove() || player->IsInRagdollState()) {
                return false;
            }
            // Acheron은 쓰러진 플레이어를 눕히기만 하고 전투 조작과 생존 상태는 그대로 둔다. 누운 채로 돌지 않게 한다.
            if (const auto* base = player->GetActorBase(); g_defeatedKeyword && base && base->HasKeyword(g_defeatedKeyword)) {
                return false;
            }
            const auto* controls = RE::ControlMap::GetSingleton();
            if (!controls || !controls->IsFightingControlsEnabled() || !controls->IsMovementControlsEnabled()) {
                return false;
            }
            const auto* form = player->GetEquippedObject(false);
            const auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon || !weapon->IsMelee() || weapon->IsHandToHandMelee()) {
                return false;
            }
            return true;
        }

        // 맞고 비틀거리거나 넘어져 몸을 가누지 못하는 동안. 엔진의 표시는 동작보다 먼저 꺼지는데, 회오리바람의 자세는 서 있거나
        // 움직이는 동작에 얹히므로 동작까지 끝나야 나온다. 그래서 그래프의 IsStaggering도 꺼질 때까지 본다.
        [[nodiscard]] bool IsReeling(RE::PlayerCharacter* player)
        {
            if (g_autoTestNoResume.load(std::memory_order_relaxed)) return false;
            const auto* state = player && player->Is3DLoaded() ? player->AsActorState() : nullptr;
            return state && (player->IsStaggering() || state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || player->IsInRagdollState());
        }

        // 결정 63, 527: 프렌지의 동작은 오른손에 대검을 들었을 때만 걸린다. 다른 무기를 들면 프렌지가 켜져 있어도 양보하지 않는다.
        [[nodiscard]] bool ShouldYieldToFrenzy(RE::PlayerCharacter* player)
        {
            if (!g_config || !g_config->yieldToFrenzy || !g_frenzyEffect || !player) {
                return false;
            }
            const auto* form = player->GetEquippedObject(false);
            const auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon || !weapon->IsTwoHandedSword()) {
                return false;
            }
            auto* mt = player->AsMagicTarget();
            return mt && mt->HasMagicEffect(g_frenzyEffect);
        }

        // 주 갱신 스레드 전용: 100ms 주기로 양보 여부를 갱신해 atomic으로 게시한다.
        void UpdateYieldToFrenzyOnMainThread(RE::PlayerCharacter* player, Clock::time_point now)
        {
            if (now - g_lastYieldCheck < kYieldCheckInterval) {
                return;
            }
            g_lastYieldCheck = now;
            g_yieldingToFrenzy.store(ShouldYieldToFrenzy(player), std::memory_order_release);
        }

        [[nodiscard]] bool PowerInputAcceptsHandLocked(Clock::time_point now) noexcept
        {
            if (g_autoTestHeld) {
                return true;
            }
            if (!g_config) {
                return false;
            }
            const bool rightFresh = g_rightHeld && (now - g_lastRightPressedAt <= kInputTimeout);
            const bool leftFresh = g_leftHeld && (now - g_lastLeftPressedAt <= kInputTimeout);

            if (g_config->powerAttackInput == "both") {
                return rightFresh || leftFresh;
            }
            if (g_config->powerAttackInput == "leftHand") {
                return leftFresh && !rightFresh && g_lastPressedHand == HeldHand::Left;
            }
            // 기본 "rightHand": 왼손과 동시 강공격(쌍수 동시 강타, C-13)은 가로채지 않고 오른손 단독 길게 누르기만 허용
            return rightFresh && !leftFresh && g_lastPressedHand == HeldHand::Right;
        }

        [[nodiscard]] bool IsChannelButtonHeldLocked(Clock::time_point now) noexcept
        {
            if (g_autoTestHeld) {
                return true;
            }
            if (g_rightHeld && (now - g_lastRightPressedAt > kInputTimeout)) {
                g_rightHeld = false;
            }
            if (g_leftHeld && (now - g_lastLeftPressedAt > kInputTimeout)) {
                g_leftHeld = false;
            }
            if (!g_config) {
                return false;
            }
            if (g_config->powerAttackInput == "both") {
                return g_rightHeld || g_leftHeld;
            }
            if (g_config->powerAttackInput == "leftHand") {
                return g_leftHeld;
            }
            return g_rightHeld;
        }

        // 엔진이 누르고 있는 버튼으로 첫 강공격을 시도하는 때.
        [[nodiscard]] double PowerAttackDelaySec() noexcept
        {
            constexpr double kEngineDefault = 0.3;
            return g_powerAttackDelay ? g_powerAttackDelay->GetFloat() : kEngineDefault;
        }

        [[nodiscard]] double HeldSecLocked() noexcept
        {
            return std::max(g_rightHeld ? g_rightHeldSec : 0.0f, g_leftHeld ? g_leftHeldSec : 0.0f);
        }

        [[nodiscard]] std::optional<std::uint8_t> FindEquippedCycloneSlot(const PersistentState& state)
        {
            const auto generation = SaveLoad::WorldGemGeneration();
            if (generation != 0) {
                // 세대 1: 콘텐츠 ID의 실행 방식(S12)과 입력 배정(강공격 누르기)으로 고른다. 무기 요구를 채우지 못하면 원래 강공격으로 둔다.
                if (!g_dataPack || !g_dataPack->IsLoaded()) {
                    return std::nullopt;
                }
                const auto resolved = Core::ResolveInput(state.inputAssignments, state.slots, Core::SkillInputSlot::PowerAttackHold,
                    EquipmentSync::ClassifyHeldWeapon(RE::PlayerCharacter::GetSingleton(), false),
                    [generation](const Core::SkillSlot& slot) {
                        return Core::GemForms::AllowsExecution(generation, slot.gem.gemId) ? Core::InputReadiness::Ready
                                                                                            : Core::InputReadiness::NotReady;
                    }, *g_dataPack);
                return resolved.disabledReason == Core::InputDisabledReason::None ? resolved.slotIndex : std::nullopt;
            }
            for (std::size_t i = 0; i < state.slots.size(); ++i) {
                const auto& slot = state.slots[i];
                if (slot.occupied && Core::GemForms::AllowsExecution(generation, slot.gem.gemId) &&
                    slot.gem.gemId == "Cyclone") {
                    return static_cast<std::uint8_t>(i);
                }
            }
            return std::nullopt;
        }

        [[nodiscard]] double RightWeaponSpeed(RE::PlayerCharacter* player, RE::FormID& id)
        {
            if (auto* form = player->GetEquippedObject(false)) {
                if (auto* weapon = form->As<RE::TESObjectWEAP>()) {
                    id = weapon->GetFormID();
                    const float speed = weapon->GetSpeed();
                    if (std::isfinite(speed) && speed > 0.0f) return speed;
                }
            }
            return 1.0;
        }

        [[nodiscard]] Core::SkillResourceCost ComputeCycleResourceCost(
            RE::PlayerCharacter* player,
            const Core::StatSnapshot& snap,
            std::uint8_t cycloneSlotIdx, double weaponSpeed)
        {
            const auto& stats = snap.slotStats[cycloneSlotIdx];
            const auto* avOwner = player->AsActorValueOwner();
            const double maxHealth = avOwner ? avOwner->GetPermanentActorValue(RE::ActorValue::kHealth) : 100.0;
            return Core::ComputeCycloneCycleCost(stats, snap,
                CombatHooks::GetBaseSkyrimMaxMagicka(player), maxHealth, weaponSpeed);
        }

        [[nodiscard]] float GetSkyrimCritWithPerks(RE::PlayerCharacter* player, RE::Actor* target)
        {
            if (!player || !target) {
                return 0.0f;
            }
            auto* avOwner = player->AsActorValueOwner();
            if (!avOwner) {
                return 0.0f;
            }
            float critPct = avOwner->GetActorValue(RE::ActorValue::kCriticalChance);
            auto* form = player->GetEquippedObject(false);
            if (auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr) {
                RE::BGSEntryPoint::HandleEntryPoint(
                    RE::BGSEntryPoint::ENTRY_POINT::kCalculateMyCriticalHitChance,
                    player, weapon, target, &critPct);
            }
            return critPct;
        }

        void RollPoePacketDamage(Core::DamagePacket& hit, Core::DamagePacket& ailments,
            double multiplier, bool fixedDamage)
        {
            std::uniform_real_distribution<double> unitDist(0.0, 1.0);
            const auto rollRange = [multiplier](const Core::DamageRange& range, double roll) {
                const double low = std::max(0.0, std::min(range.min, range.max));
                const double high = std::max(low, std::max(range.min, range.max));
                const double damage = (low + (high - low) * roll) * multiplier;
                return Core::DamageRange{ damage, damage };
            };
            for (std::size_t i = 0; i < hit.byType.size(); ++i) {
                auto& hitRange = hit.byType[i];
                auto& ailmentRange = ailments.byType[i];
                const bool variable = std::abs(hitRange.max - hitRange.min) > 1e-6 ||
                    std::abs(ailmentRange.max - ailmentRange.min) > 1e-6;
                const double roll = fixedDamage ? 0.5 : (variable ? unitDist(t_rng) : 0.0);
                hitRange = rollRange(hitRange, roll);
                ailmentRange = rollRange(ailmentRange, roll);
            }
        }

        [[nodiscard]] RE::FormID VfxLocalIdForGem(std::string_view gemId) noexcept
        {
            if (gemId == "IceNova") return FormIds::kVfxIceNova;
            if (gemId == "ShockNova") return FormIds::kVfxShockNova;
            return 0;
        }

        [[nodiscard]] float CycloneRadius(const Core::ComputedSkillStats& stats) noexcept
        {
            return static_cast<float>(kCycloneBaseRadius * std::max(0.25, stats.areaMult));
        }

        void ExecuteCycloneAreaHit(
            RE::PlayerCharacter* player,
            std::uint8_t cycloneSlotIdx,
            const PersistentState& state,
            const Core::StatSnapshot& snap,
            bool leftHand,
            const Core::WarcryEmpowerment& empowerment)
        {
            if (!player || !g_dataPack || !g_config || cycloneSlotIdx >= Core::kSkillSlotCount) {
                return;
            }
            const auto generation = g_queue ? g_queue->CurrentGeneration() : 0;
            const auto& cycStats = snap.slotStats[cycloneSlotIdx];
            const float radius = CycloneRadius(cycStats);
            const auto targets = SkillExecution::CollectHostileTargets(player, player->GetPosition(), radius);
            MeleeProbe::RecordSpin(*player, radius, targets.size());
            if (targets.empty()) {
                return;
            }

            std::uniform_real_distribution<double> unitDist(0.0, 1.0);
            auto* playerAv = player->AsActorValueOwner();
            const double baseMaxMagicka = CombatHooks::GetBaseSkyrimMaxMagicka(player);

            for (const auto& target : targets) {
                if (!target || target->IsDead()) {
                    continue;
                }
                auto* targetAv = target->AsActorValueOwner();
                if (!targetAv) {
                    continue;
                }

                // 결정 51 + 3단계 Resolute Technique: RT 할당 시 스카이림 치명타 퍽 포함 모든 치명타를 차단
                const int forced = CombatHooks::GetTestCritOverride();
                bool isCrit = forced == 1;
                if (forced < 0 && !snap.resoluteTechnique) {
                    const double skyrimCritPct = static_cast<double>(GetSkyrimCritWithPerks(player, target.get()));
                    const double totalCritPct = std::clamp(cycStats.EffectiveCritChancePct() + skyrimCritPct, 0.0, 100.0);
                    isCrit = (unitDist(t_rng) * 100.0) < totalCritPct;
                }

                const double critMultiplier = isCrit ? std::max(1.0, cycStats.critMultiplierPct / 100.0) : 1.0;
                auto poeHit = cycStats.baseHitDamage;
                auto targetHit = cycStats.targetAilmentHitDamage;
                cycStats.warcryGain.Apply(empowerment, poeHit, targetHit, cycStats.dealNoElemental, cycStats.dealNoChaos);
                if (Core::HasRandomElementExtra(poeHit) || Core::HasRandomElementExtra(targetHit.basis)) {
                    const auto chosen = std::uniform_int_distribution<std::size_t>(0, 2)(t_rng);
                    poeHit = Core::ResolveRandomElementExtra(poeHit, chosen);
                    targetHit.basis = Core::ResolveRandomElementExtra(targetHit.basis, chosen);
                }
                Core::DamagePacket ailmentDamage;
                const auto life = PassiveRuntime::TargetLife(target.get(), targetHit.NeedsOpening(isCrit ? cycStats.targetCritical.openingPct : 0.0));
                (void)ResolveTargetAilmentHit(target.get(), poeHit, targetHit, ailmentDamage,
                    isCrit ? cycStats.targetCritical : Core::TargetCriticalBonus{}, &life);
                if (cycStats.supportDamage.closeCombatPct > 0.0) {
                    const double metres = player->GetPosition().GetDistance(target->GetPosition()) /
                        (10.0 * Core::kPoe2ToSkyrimDistanceScale);
                    cycStats.supportDamage.ApplyCloseCombat(metres, poeHit, ailmentDamage);
                }
                RollPoePacketDamage(poeHit, ailmentDamage, critMultiplier, forced >= 0);
                const double convertedSkyrimDmg = Core::ConvertOffenseHit(
                    poeHit.TotalAverage(), snap.exileLevel, *g_dataPack, *g_config);

                const float healthBefore = targetAv->GetActorValue(RE::ActorValue::kHealth);
                bool absorbedByMonsterEs = false;
                double dealtBeforeDifficulty = 0.0, physicalBeforeDifficulty = 0.0;
                {
                    const ScopedCycloneHitContext hitCtx(convertedSkyrimDmg, Core::PhysicalDamageFraction(poeHit),
                        isCrit, target->GetFormID(), &absorbedByMonsterEs, &poeHit, &snap, &dealtBeforeDifficulty,
                        cycStats.elementalPenetration ? cycStats.penetrationPct : Core::DamageTypeValues{}, &physicalBeforeDifficulty);
                    SkillExecution::DealWeaponHit(player, target.get(), leftHand);
                }
                const float healthAfter = targetAv->GetActorValue(RE::ActorValue::kHealth);
                MeleeProbe::RecordSpinDamage(*target, convertedSkyrimDmg, healthBefore, healthAfter);
                const bool dealtDamage = target->IsDead() || (healthAfter < healthBefore - 1e-4f) || absorbedByMonsterEs;
                if (dealtDamage) {
                    PassiveRuntime::RecordHit({ target.get(), isCrit, true, &snap, generation, Core::IsOpening(life) ? targetHit.openingLife : 0.0 });
                    RallyRuntime::OnMeleeHit(target.get(), empowerment, false);
                    g_telDealDamageHits.fetch_add(1, std::memory_order_relaxed);
                    g_telHealthDealt.fetch_add(std::max(0.0f, healthBefore - healthAfter), std::memory_order_relaxed);
                    if (isCrit) {
                        g_telCritHits.fetch_add(1, std::memory_order_relaxed);
                        if (Core::HasElementalHitDamage(poeHit)) {
                            CombatHooks::NotifyPlayerElementalCrit();
                        }
                    }
                    // 5단계(결정 163): 사이클론 타격 시 원소·출혈·중독 상태이상 적용
                    Core::SkillAilmentModifiers modifiers;
                    modifiers.twoHandMelee = snap.twoHandMelee;
                    modifiers.poisonChancePct = cycStats.supportPoisonChancePct;
                    modifiers.heavyStunCharges = cycStats.supportHeavyStunCharges;
                    modifiers.cannotPoison = cycStats.dealNoChaos;
                    modifiers.rageMeleeHit = true;
                    modifiers.rageSupport = cycStats.supportDamage.rageMeleeHit;
                    modifiers.rageAxeHit = snap.mainHandAxe;
                    modifiers.hand = Core::AttackHand::Both;
                    if (snap.passiveAilments.choiceRules) {
                        const auto& local = snap.weaponLocal[static_cast<std::size_t>(modifiers.hand)];
                        modifiers.weaponArmourBreak = local.flatArmourBreak;
                        modifiers.weaponSunderChancePct = local.sunderChancePct;
                    }
                    if (convertedSkyrimDmg > 0.0) {
                        const double poePerPoint = poeHit.TotalAverage() / convertedSkyrimDmg;
                        modifiers.damageDealtPoe = dealtBeforeDifficulty * poePerPoint;
                        PassiveRuntime::RecordAttackRecovery(snap, modifiers.hand, physicalBeforeDifficulty * poePerPoint);
                    }
                    (void)AilmentRuntime::ApplyPlayerHitAilments(
                        target.get(), ailmentDamage,
                        isCrit, AilmentRuntime::HitKind::Attack,
                        cycStats.igniteChancePct, snap.starforgeShock, 0.0, 0.0, 0.0, false, 0.0, modifiers,
                        cycStats.elementalPenetration ? &cycStats.penetrationPct : nullptr, true, life);
                    if (isCrit) {
                        // P4b-3: 사이클론 치명타는 치명타 시 시전 에너지를 만든다(MetaRuntime은 세대 1에서만 처리).
                        MetaRuntime::ReportCrit(target.get(), poeHit.TotalAverage(), false);
                    }
                }

                // M7 치명타 시 시전(CoC): 실제 체력 감소 > 0이고 치명타였으면(치명타 처치 포함, 결정 129) 즉시 발동 판정
                if (isCrit && dealtDamage && g_skillSystem && g_queue && playerAv) {
                    const double curMagicka = CombatHooks::SpendableMagicka(*playerAv);
                    const double curHealth = playerAv->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(snap, player);
                    const double maxHealth = std::max(1.0, static_cast<double>(playerAv->GetPermanentActorValue(RE::ActorValue::kHealth)));
                    auto cast = g_skillSystem->TryTriggerOnCrit(
                        cycloneSlotIdx, snap, state.slots, curMagicka, baseMaxMagicka, *g_dataPack, *g_config,
                        curHealth, maxHealth);
                    if (cast) {
                        g_telCocTriggers.fetch_add(1, std::memory_order_relaxed);
                        const double healthCost = std::min(PassiveRuntime::SpendOverflow(snap, player, cast->skyrimHealthCost),
                            std::max(0.0, static_cast<double>(playerAv->GetActorValue(RE::ActorValue::kHealth)) - 1.0));
                        if (healthCost > 0.0) {
                            playerAv->ModActorValue(
                                RE::ACTOR_VALUE_MODIFIER::kDamage,
                                RE::ActorValue::kHealth,
                                -static_cast<float>(healthCost));
                        }
                        if (cast->skyrimMagickaCost > 0.0) {
                            CombatHooks::SpendMagicka(*playerAv, cast->skyrimMagickaCost);
                        }

                        const bool isNovaSpell = (cast->gemId == "IceNova" || cast->gemId == "ShockNova");
                        if (!isNovaSpell) {
                            // 5단계(결정 163): CoC 발동 투사체·연쇄 주문(Fireball/FreezingPulse/Arc/Spark)은
                            // 플레이어→대상 방향으로 ProjectileRuntime으로 발사한다.
                            auto castCopy = *cast;
                            const auto targetPos = target->GetPosition();
                            g_queue->EnqueueForGeneration(generation, [castCopy = std::move(castCopy), targetPos]() {
                                if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                                    return;
                                }
                                auto* pl = RE::PlayerCharacter::GetSingleton();
                                if (!pl || pl->IsDead()) return;
                                RE::NiPoint3 aimOrigin{};
                                RE::NiPoint3 aimDir{};
                                ProjectileRuntime::ComputePlayerAim(pl, aimOrigin, aimDir);
                                const RE::NiPoint3 toTarget{
                                    targetPos.x - aimOrigin.x,
                                    targetPos.y - aimOrigin.y,
                                    (targetPos.z + 75.0f) - aimOrigin.z
                                };
                                const float len = std::sqrt(toTarget.x * toTarget.x + toTarget.y * toTarget.y + toTarget.z * toTarget.z);
                                if (len > 1e-3f) {
                                    aimDir = RE::NiPoint3{ toTarget.x / len, toTarget.y / len, toTarget.z / len };
                                }
                                if (g_skillSystem) g_skillSystem->EnterTriggerDepth();
                                try {
                                    if (ProjectileRuntime::LaunchSpellDelivery(castCopy, aimOrigin, aimDir)) {
                                        g_telCocExecutions.fetch_add(1, std::memory_order_relaxed);
                                        g_telCocTargetsHit.fetch_add(1, std::memory_order_relaxed);
                                    }
                                } catch (...) {
                                }
                                if (g_skillSystem) g_skillSystem->ExitTriggerDepth();
                            });
                        } else {
                            // 발동 노바 주문(IceNova/ShockNova): 발동 시점에 피해 롤·치명타를 고정하고 대상 좌표에서 폭발+상태이상 적용
                            Core::TargetAilmentHitDamage spellTargetHit;
                            const auto spellHit = forced >= 0
                                ? RollSpellHit(*cast, 0.5, forced == 1 ? 0.0 : 1.0, 1.0, spellTargetHit)
                                : RollSpellHit(*cast, unitDist(t_rng), unitDist(t_rng), 1.0, spellTargetHit);

                            const RE::NiPoint3 origin = target->GetPosition();
                            const float spellRadius = static_cast<float>(kNovaBaseRadius * std::max(0.25, cast->areaMult));
                            const RE::FormID vfxId = VfxLocalIdForGem(cast->gemId);
                            const auto domType = cast->gemId == "ShockNova"
                                ? Core::DamageType::Lightning : Core::DamageType::Cold;

                            g_queue->EnqueueForGeneration(generation,
                                [origin, spellRadius, spellHit, vfxId, domType, spellTargetHit, linger = Core::LingerOf(cast->gemId)]() {
                                if (MapDeviceRuntime::IsUninstallCleanupActive()) {
                                    return;
                                }
                                if (g_skillSystem) {
                                    g_skillSystem->EnterTriggerDepth();
                                }
                                try {
                                    const auto hits = ExecuteSpellNova(
                                        origin, spellRadius, spellHit, vfxId, domType, spellTargetHit);
                                    if (linger) ProjectileRuntime::DrawLinger(*linger, origin, spellRadius);
                                    if (domType == Core::DamageType::Cold) CameraShake::Play(Core::ShakeKind::IceNova, origin);
                                    g_telCocExecutions.fetch_add(1, std::memory_order_relaxed);
                                    g_telCocTargetsHit.fetch_add(hits, std::memory_order_relaxed);
                                    // 검수 M3: Elemental Overload는 원소 피해 주문이 실제로 1명 이상 적중했을 때만 발동
                                    if (hits > 0 && spellHit.isCrit && Core::HasElementalHitDamage(spellHit.poeDamage)) {
                                        CombatHooks::NotifyPlayerElementalCrit();
                                    }
                                } catch (...) {
                                }
                                if (g_skillSystem) {
                                    g_skillSystem->ExitTriggerDepth();
                                }
                            });
                        }
                    }
                }
            }
        }

        [[nodiscard]] bool PowerInputAcceptsHand()
        {
            std::scoped_lock lock(g_mutex);
            return PowerInputAcceptsHandLocked(Clock::now());
        }

        // 이 공격으로 회오리바람을 시작할 수 있는지 본다. begin이면 시작한다(결정 54, 97, 122, 128, 150 ①).
        // 어느 손의 버튼인지는 부르는 쪽이 PowerInputAcceptsHand로 확인한다.
        [[nodiscard]] bool OfferCyclone(bool begin)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (SkillCombo::Reserves(Core::SkillInputSlot::PowerAttack)) return false;
            const auto state = SaveLoad::GetStateCopy();
            const auto cycSlot = FindEquippedCycloneSlot(state);
            const auto snap = g_statEngine->GetSnapshot();
            const auto* values = player ? player->AsActorValueOwner() : nullptr;
            if (!values || !cycSlot || !snap) return false;
            const bool gemReqOk = !(g_config && g_config->enforceGemRequirements) ||
                snap->slotStats[*cycSlot].requirementMet;
            const bool allowed = gemReqOk && IsPlayerAllowedForCyclone(player);
            const double magicka = CombatHooks::SpendableMagicka(*values);
            const double health = values->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(*snap, player);
            RE::FormID rightId = 0;
            const auto costs = ComputeCycleResourceCost(player, *snap, *cycSlot, RightWeaponSpeed(player, rightId));
            std::scoped_lock lock(g_mutex);
            return begin ? g_machine.TryBeginFromPowerAttack(true, false, allowed, magicka, costs.magicka, health, costs.health) :
                           g_machine.CanBeginFromPowerAttack(true, false, allowed, magicka, costs.magicka, health, costs.health);
        }

        // 누르고 있는 공격을 회오리바람으로 바꾼다.
        [[nodiscard]] bool StartCyclone(bool leftHand)
        {
            if (!OfferCyclone(true)) return false;
            NativeAttackRuntime::ConvertStrikeToPower(leftHand);
            PassiveRuntime::Record(Core::PassiveCondition::Attacked);
            return true;
        }

        // ---- 훅 & 이벤트 싱크 ----
        // 지구력이 0이면 엔진은 강공격 시작 이벤트를 보내지 않아 회오리바람도 시작하지 못한다. 회오리바람은 지구력을 쓰지 않으므로(결정 95)
        // 이 강공격이 회오리바람으로 바뀔 때만 지구력 비용이 없다고 답한다(결정 540).
        struct AttackStaminaCostHook
        {
            using Fn = float (*)(RE::ActorValueOwner*, RE::BGSAttackData*);

            static float Thunk(RE::ActorValueOwner* a_owner, RE::BGSAttackData* a_attack)
            {
                const float cost = reinterpret_cast<Fn>(originalAddr.load(std::memory_order_acquire))(a_owner, a_attack);
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!player || a_owner != player->AsActorValueOwner() || !a_attack || cost <= 0.0f ||
                    a_owner->GetActorValue(RE::ActorValue::kStamina) > 0.0f) {
                    return cost;
                }
                if (!g_dataPack || !g_dataPack->IsLoaded() || MapDeviceRuntime::IsUninstallCleanupActive() ||
                    g_yieldingToFrenzy.load(std::memory_order_acquire) || a_attack->event.empty() ||
                    !Core::CycloneStateMachine::IsPowerAttackStartEvent(a_attack->event.c_str()) || !PowerInputAcceptsHand() || !OfferCyclone(false)) {
                    return cost;
                }
                g_telStaminaWaived.fetch_add(1, std::memory_order_relaxed);
                return 0.0f;
            }

            static void Install()
            {
                const auto site = REL::ID(Addresses::kAeAttackActionId).address() + Addresses::kAeAttackStaminaCostCall;
                auto& trampoline = SKSE::GetTrampoline();
                if (*reinterpret_cast<const std::uint8_t*>(site) != 0xE8 || trampoline.free_size() < 14) {
                    SKSE::log::error("CycloneRuntime: attack stamina check not hooked; Cyclone will not start at zero stamina.");
                    return;
                }
                originalAddr.store(REL::ID(Addresses::kAeGetAttackStaminaCostId).address(), std::memory_order_release);
                originalAddr.store(trampoline.write_call<5>(site, Thunk), std::memory_order_release);
            }

            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        // 공격 동작이 몸을 미는 거리. 엔진도 가까운 적 앞에서는 이 함수에서 0으로 만든다.
        struct ModifyMovementDataHook
        {
            static void Thunk(RE::PlayerCharacter* a_this, float a_deltaSec, RE::NiPoint3& a_translation, RE::NiPoint3& a_rotation)
            {
                original(a_this, a_deltaSec, a_translation, a_rotation);
                if (MapDeviceRuntime::IsUninstallCleanupActive() || g_autoTestLunge.load(std::memory_order_relaxed)) {
                    return;
                }
                // 이동 키를 누르고 있거나 자동 달리기 중이면 플레이어가 가려는 것이므로 그대로 둔다. 자동 달리기는 moveInputVec에 나타나지 않는다.
                const auto* controls = RE::PlayerControls::GetSingleton();
                const bool steering = controls &&
                    (controls->data.autoMove || controls->data.moveInputVec.x != 0.0f || controls->data.moveInputVec.y != 0.0f);
                const RE::NiPoint2 wanted{ a_translation.x, a_translation.y };
                bool held = false, spinning = false;
                {
                    std::scoped_lock lock(g_mutex);
                    spinning = g_machine.IsActive();
                    held = PowerInputAcceptsHandLocked(Clock::now());
                    if (!spinning) {
                        g_lunge.Apply(a_deltaSec, !steering && held, a_translation.x, a_translation.y);
                    } else if (!steering) {
                        a_translation.x = a_translation.y = 0.0f;  // 끊은 공격 동작이 섞여 사라지는 동안의 이동
                    }
                }
                MeleeProbe::RecordMove(a_deltaSec, wanted, a_translation, held, steering, spinning);
            }

            static inline REL::Relocation<decltype(Thunk)> original;
        };

        struct NotifyAnimationGraphHook
        {
            // P4b-4 R0 탐침: 들어가는 이벤트와 결과(원래 함수가 거절했는지, 사이클론이 삼켰는지)를 조기 반환보다 앞에서 남긴다.
            static bool Thunk(RE::IAnimationGraphManagerHolder* a_this, const RE::BSFixedString& a_event)
            {
                const bool fromPlugin = t_sendingGraphEvent;
                const bool result = ThunkImpl(a_this, a_event);
                const auto name = a_event.empty() ? std::string_view{} : std::string_view(a_event.c_str());
                if (MeleeProbe::Active()) {
                    MeleeProbe::RecordNotify(name, result, fromPlugin);
                }
                // P4b-4 R2: 그래프가 받아들인 공격 시작만 확정한다(사이클론이 삼킨 강공격·플러그인이 보낸 이벤트는 제외).
                if (result && !fromPlugin && !name.empty()) {
                    NativeAttackRuntime::OnPlayerGraphEvent(name);
                }
                return result;
            }

            static bool ThunkImpl(RE::IAnimationGraphManagerHolder* a_this, const RE::BSFixedString& a_event)
            {
                const auto callOrig = [&]() -> bool {
                    const auto orig = originalAddr.load(std::memory_order_acquire);
                    if (orig == 0) {
                        return false;
                    }
                    using Fn = bool (*)(RE::IAnimationGraphManagerHolder*, const RE::BSFixedString&);
                    return reinterpret_cast<Fn>(orig)(a_this, a_event);
                };

                if (t_sendingGraphEvent || !g_config || !g_statEngine || !g_dataPack || !g_dataPack->IsLoaded() ||
                    MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return callOrig();
                }

                const std::string_view evName = a_event.empty() ? std::string_view{} : std::string_view(a_event.c_str());
                if (evName.empty()) {
                    return callOrig();
                }

                // 결정 63: 프렌지 양보 중에는 경직·공격 이벤트를 일절 가로채지 않고 통과시킨다(lock-free atomic 읽기).
                const bool yielding = g_yieldingToFrenzy.load(std::memory_order_acquire);
                if (yielding) {
                    return callOrig();
                }

                // 1. 경직 시작 이벤트 처리(결정 56, 150 ③ + 3단계 Unwavering Stance)
                // (결정 63 프렌지 양보 검사 뒤에 위치하므로 프렌지 양보 우선권 유지)
                if (Core::CycloneStateMachine::IsStaggerStartEvent(evName)) {
                    const auto snap = g_statEngine->GetSnapshot();
                    if ((snap && snap->unwaveringStance) || SwordSkillRuntime::KeepsFooting()) {
                        g_telStaggersSwallowed.fetch_add(1, std::memory_order_relaxed);
                        return false;
                    }
                    auto* player = RE::PlayerCharacter::GetSingleton();
                    float mag = 1.0f;
                    const bool known = player && player->GetGraphVariableFloat("staggerMagnitude", mag);
                    Core::CycloneStaggerDecision dec;
                    {
                        std::scoped_lock lock(g_mutex);
                        dec = g_machine.OnStaggerStart(known ? static_cast<double>(mag) : 1.0, g_config->channelIgnoreStagger);
                        if (!dec.swallowEvent) g_lunge.Cancel();
                    }
                    if (dec.swallowEvent) {
                        g_telStaggersSwallowed.fetch_add(1, std::memory_order_relaxed);
                        return false;
                    }
                    if (dec.abortedChannel) {
                        g_telStaggersAborted.fetch_add(1, std::memory_order_relaxed);
                        g_needVisualCleanup.store(true, std::memory_order_release);
                    }
                    return callOrig();
                }

                // 2. 채널링 중에는 엔진이 계속 보내는 일반/강공격 시작 이벤트를 모두 삼켜 바닐라 공격 끼어듦을 차단한다.
                if (Core::CycloneStateMachine::IsAttackStartEvent(evName)) {
                    bool alreadyActive = false;
                    {
                        std::scoped_lock lock(g_mutex);
                        alreadyActive = g_machine.IsActive();
                    }
                    if (alreadyActive) {
                        return false;
                    }
                }

                // 3. 비활성 상태에서 강공격 시작 이벤트만 선택적으로 가로챈다(결정 54, 150 ①).
                if (Core::CycloneStateMachine::IsPowerAttackStartEvent(evName)) {
                    // 비틀거리는 동작의 끝이나 일어나는 중에도 엔진은 강공격을 시도한다. 그때 시작하면 자세 없이 몸만 돌므로 받아만 두고,
                    // 몸을 가누면 Tick이 시작한다(결정 547).
                    const bool accepted = PowerInputAcceptsHand() && (IsReeling(RE::PlayerCharacter::GetSingleton()) ?
                        OfferCyclone(false) : StartCyclone(evName.find("LeftHand") != std::string_view::npos));
                    {
                        std::scoped_lock lock(g_mutex);
                        g_lunge.Cancel();
                    }
                    if (accepted) {
                        return false;  // 강공격 모션 대신 첫 주 갱신에서 사이클론 시작(결정 128)
                    }
                } else if (Core::CycloneStateMachine::IsAttackStartEvent(evName)) {
                    // 방패를 들면 엔진이 AttackButtonSink보다 먼저 버튼을 처리해, 이 이벤트가 버튼이 눌렸다는 기록보다 먼저 온다.
                    // 그래서 여기서는 버튼을 묻지 않는다. 다른 손의 공격은 이동을 붙드는 ModifyMovementDataHook이 걸러 낸다(결정 537).
                    const bool offered = OfferCyclone(false);
                    MeleeProbe::RecordOffer(evName, offered);
                    if (offered) {
                        std::scoped_lock lock(g_mutex);
                        g_lunge.Begin();
                    }
                }

                return callOrig();
            }

            static inline std::atomic<std::uintptr_t> originalAddr{ 0 };
        };

        class AttackButtonSink final : public RE::BSTEventSink<RE::InputEvent*>
        {
        public:
            static AttackButtonSink& Get()
            {
                static AttackButtonSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                RE::InputEvent* const* a_events,
                RE::BSTEventSource<RE::InputEvent*>*) override
            {
                if (!a_events || !g_config || MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* ui = RE::UI::GetSingleton();
                const bool paused = ui && ui->GameIsPaused();
                auto* controls = RE::ControlMap::GetSingleton();
                auto* userEvents = RE::UserEvents::GetSingleton();

                for (auto* ev = *a_events; ev; ev = ev->next) {
                    const auto* btn = ev->AsButtonEvent();
                    if (!btn) {
                        continue;
                    }
                    const auto dev = btn->GetDevice();
                    const auto code = btn->GetIDCode();

                    std::uint32_t rightKey = (dev == RE::INPUT_DEVICE::kGamepad) ? 0x0Au : 0u;
                    std::uint32_t leftKey = (dev == RE::INPUT_DEVICE::kGamepad) ? 0x09u : 1u;
                    if (controls && userEvents) {
                        const auto mappedR = controls->GetMappedKey(userEvents->rightAttack, dev);
                        const auto mappedL = controls->GetMappedKey(userEvents->leftAttack, dev);
                        if (mappedR != RE::ControlMap::kInvalid) rightKey = mappedR;
                        if (mappedL != RE::ControlMap::kInvalid) leftKey = mappedL;
                    }

                    const bool isRight = (code == rightKey);
                    const bool isLeft = (code == leftKey);
                    if (!isRight && !isLeft) {
                        continue;
                    }

                    // CommonLibSSE-NG ButtonEvent: 1프레임 짧은 뗌에서 IsUp()은 HeldDuration==0이라 false이므로
                    // 프로토타입 2와 동일하게 !IsPressed()로 뗌을 판정한다.
                    const bool pressed = btn->IsPressed();
                    const auto now = Clock::now();

                    std::scoped_lock lock(g_mutex);
                    if (pressed && !paused) {
                        if (isRight) {
                            g_rightHeld = true;
                            g_rightHeldSec = btn->HeldDuration();
                            g_lastRightPressedAt = now;
                            if (btn->IsDown()) {
                                g_lastPressedHand = HeldHand::Right;
                            }
                        }
                        if (isLeft) {
                            g_leftHeld = true;
                            g_leftHeldSec = btn->HeldDuration();
                            g_lastLeftPressedAt = now;
                            if (btn->IsDown()) {
                                g_lastPressedHand = HeldHand::Left;
                            }
                        }
                    } else if (!pressed) {
                        if (isRight) {
                            g_rightHeld = false;
                        }
                        if (isLeft) {
                            g_leftHeld = false;
                        }
                    }
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            AttackButtonSink() = default;
        };

        class MenuPauseSink final : public RE::BSTEventSink<RE::MenuOpenCloseEvent>
        {
        public:
            static MenuPauseSink& Get()
            {
                static MenuPauseSink instance;
                return instance;
            }

            RE::BSEventNotifyControl ProcessEvent(
                const RE::MenuOpenCloseEvent* event,
                RE::BSTEventSource<RE::MenuOpenCloseEvent>*) override
            {
                if (!event || !event->opening || MapDeviceRuntime::IsUninstallCleanupActive()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                auto* ui = RE::UI::GetSingleton();
                if (!ui || !ui->GameIsPaused()) {
                    return RE::BSEventNotifyControl::kContinue;
                }
                // 결정 150 ④: 일시정지 메뉴 진입 시 즉시 채널링 종료 및 주 갱신 시각 정리 플래그 설정
                bool wasActive = false;
                {
                    std::scoped_lock lock(g_mutex);
                    wasActive = g_machine.ForceStop();
                    g_rightHeld = false;
                    g_leftHeld = false;
                    g_autoTestHeld = false;
                }
                if (wasActive) {
                    g_telMenuStops.fetch_add(1, std::memory_order_relaxed);
                    g_needVisualCleanup.store(true, std::memory_order_release);
                }
                return RE::BSEventNotifyControl::kContinue;
            }

        private:
            MenuPauseSink() = default;
        };
    }

    double CycloneRuntime::CurrentRateMultiplier(const Core::ComputedSkillStats& stats)
    {
        if (!stats.CostPerSecond()) return 1.0;
        auto* player = RE::PlayerCharacter::GetSingleton();
        RE::FormID id = 0;
        return Core::CycloneRateMultiplier(stats, player ? RightWeaponSpeed(player, id) : 1.0);
    }

    bool CycloneRuntime::Install(
        Core::CommandQueue* queue,
        Core::StatEngine* statEngine,
        Core::SkillSystem* skillSystem,
        const Core::DataPack* dataPack,
        const Core::Config* config)
    {
        if (g_installed) {
            return true;
        }
        g_queue = queue;
        g_statEngine = statEngine;
        g_skillSystem = skillSystem;
        g_dataPack = dataPack;
        g_config = config;

        if (auto* handler = RE::TESDataHandler::GetSingleton()) {
            if (g_config && g_config->yieldToFrenzy) {
                g_frenzyEffect = handler->LookupForm<RE::EffectSetting>(kFrenzyEffectLocalId, kFrenzyPlugin);
            }
            g_defeatedKeyword = handler->LookupForm<RE::BGSKeyword>(kDefeatedKeywordLocalId, kAcheronPlugin);
        }

        g_powerAttackDelay = RE::GetINISetting("fInitialPowerAttackDelay:Controls");

        // PlayerCharacter IAnimationGraphManagerHolder::NotifyAnimationGraph (VTABLE[3], slot 0x1)
        REL::Relocation<std::uintptr_t> graphVtable{ RE::VTABLE_PlayerCharacter[3] };
        const auto slotAddr = graphVtable.address() + Addresses::kNotifyAnimationGraphVtableSlot * sizeof(std::uintptr_t);
        const auto current = *reinterpret_cast<const std::uintptr_t*>(slotAddr);
        NotifyAnimationGraphHook::originalAddr.store(current, std::memory_order_release);
        const auto prev = graphVtable.write_vfunc(Addresses::kNotifyAnimationGraphVtableSlot, NotifyAnimationGraphHook::Thunk);
        NotifyAnimationGraphHook::originalAddr.store(prev, std::memory_order_release);
        ModifyMovementDataHook::original = REL::Relocation<std::uintptr_t>{ RE::VTABLE_PlayerCharacter[0] }.write_vfunc(
            Addresses::kModifyMovementDataVtableSlot, ModifyMovementDataHook::Thunk);
        AttackStaminaCostHook::Install();
        CycloneClip::Install();

        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink(&AttackButtonSink::Get());
        }
        if (auto* ui = RE::UI::GetSingleton()) {
            ui->AddEventSink<RE::MenuOpenCloseEvent>(&MenuPauseSink::Get());
        }

        SaveLoad::AddRevertCallback([]() {
            {
                std::scoped_lock lock(g_mutex);
                g_machine.ForceStop();
                g_lunge.Cancel();
                g_rightHeld = false;
                g_leftHeld = false;
                g_autoTestHeld = false;
                g_lastPressedHand = HeldHand::None;
            }
            if (g_skillSystem) {
                g_skillSystem->ResetOnRevert();
            }
            g_yieldingToFrenzy.store(false, std::memory_order_release);
            g_needVisualCleanup.store(true, std::memory_order_release);
            g_spinRestorePending = g_spinActive;
            g_spinActive = false;
            g_spin.Reset();
            CycloneClip::Release();
            g_view = {};
            g_activeRightWeaponId = 0;
        });

        g_installed = true;
        SKSE::log::info("CycloneRuntime: NotifyAnimationGraph and ModifyMovementData hooks, input/menu sinks installed (yieldToFrenzy={}, powerAttackDelay={:.2f}s{}).",
            g_frenzyEffect != nullptr, PowerAttackDelaySec(), g_powerAttackDelay ? "" : ", INI setting not found");
        return true;
    }

    void CycloneRuntime::Tick(double deltaSec, bool gamePaused)
    {
        if (g_skillSystem) {
            g_skillSystem->TickCooldowns(deltaSec, gamePaused || DaggerSkillRuntime::Hidden());
        }

        if (!g_statEngine || !g_dataPack || !g_config || !g_dataPack->IsLoaded()) {
            return;
        }
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) {
            return;
        }

        const auto now = Clock::now();
        // 결정 63: 비활성 시에도 주 갱신 스레드에서 100ms 주기로 프렌지 상태를 갱신한다.
        UpdateYieldToFrenzyOnMainThread(player, now);

        const bool yielding = g_yieldingToFrenzy.load(std::memory_order_acquire);
        const bool reeling = IsReeling(player);
        const auto* actorState = player->AsActorState();
        const bool weaponOut = actorState && actorState->GetWeaponState() == RE::WEAPON_STATE::kDrawn;
        RE::FormID currentRightWeaponId = 0;
        const double weaponSpeed = RightWeaponSpeed(player, currentRightWeaponId);
        // C-13: 채널링 도중 오른손 무기가 다른 FormID로 바뀌면 즉시 종료
        const bool weaponSwitched = g_activeRightWeaponId != 0 && currentRightWeaponId != g_activeRightWeaponId;
        bool isActive = false;
        bool held = false;
        bool recovered = false;
        bool leftHand = false;
        {
            std::scoped_lock lock(g_mutex);
            isActive = g_machine.IsActive();
            held = IsChannelButtonHeldLocked(now);
            leftHand = g_lastPressedHand == HeldHand::Left;
            recovered = g_resume.Update(!gamePaused && !yielding && PowerInputAcceptsHandLocked(now), HeldSecLocked(), PowerAttackDelaySec(),
                reeling || (isActive && (!weaponOut || weaponSwitched)), weaponOut);
        }

        // 비틀거리거나 무기를 바꾸는 동안 엔진이 강공격으로 바꾸지 못한 버튼은 여기서 이어받는다. 기다리면 최대 2초 뒤에야 다시 돈다(결정 547).
        if (recovered && !isActive && StartCyclone(leftHand)) {
            isActive = true;
            g_telResumed.fetch_add(1, std::memory_order_relaxed);
        }

        if (!isActive) {
            g_activeRightWeaponId = 0;  // 경직이나 메뉴가 Tick 밖에서 끊은 회전의 무기를 다음 회전과 견주지 않는다
            // 비활성 상태일 때만 지연된 OAR 0 복원 및 NPC 회전 복원을 안전하게 처리(새 채널링 덮어쓰기 레이스 방지)
            if (g_needVisualCleanup.exchange(false, std::memory_order_acq_rel)) {
                SetOarGate(player, 0.0f);
                g_spin.Cut();
            }
            if (g_spin.Settling() && gamePaused) {
                SetOarGate(player, 0.0f);
                TryRestoreSpinNode(player);
            } else if (g_spin.Settling()) {
                const auto* actor = player->AsActorState();
                if (!IsPlayerAllowedForCyclone(player) || !actor ||
                    actor->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone) {
                    SetOarGate(player, 0.0f);
                    g_spin.Cut();
                }
                RunSpinDown(player, deltaSec);
            } else if (g_spinActive || g_spinRestorePending) {
                TryRestoreSpinNode(player);
            }
            return;
        }

        const auto state = SaveLoad::GetStateCopy();
        const auto cycSlot = FindEquippedCycloneSlot(state);
        const auto snap = g_statEngine->GetSnapshot();
        if (!cycSlot || !snap) {
            StopNowOnMainThread(player);
            return;
        }

        const bool gemReqOk = !(g_config && g_config->enforceGemRequirements) ||
            snap->slotStats[*cycSlot].requirementMet;

        const bool allowed = !yielding && !weaponSwitched && gemReqOk && IsPlayerAllowedForCyclone(player);

        auto* avOwner = player->AsActorValueOwner();
        const auto costs = ComputeCycleResourceCost(player, *snap, *cycSlot, weaponSpeed);

        // C-13: 마무리 시간은 0.15초 고정이 아니라 현재 회전 주기의 남은 바퀴(최대 약 1/3초)로 산출
        const double effectiveRate = std::max(0.25, weaponSpeed * snap->slotStats[*cycSlot].attackSpeedMult);
        const double cycleSec = 1.0 / effectiveRate;
        const double computedOutroSec = std::clamp(cycleSec * 0.5, 0.06, 0.33);

        Core::CycloneTickInput in;
        in.deltaSec = deltaSec;
        in.gamePaused = gamePaused;
        in.buttonHeld = held;
        in.playerAllowed = allowed && avOwner;
        in.weaponSpeed = weaponSpeed;
        in.poeAttackSpeedMult = snap->slotStats[*cycSlot].attackSpeedMult;
        in.currentMagicka = avOwner ? CombatHooks::SpendableMagicka(*avOwner) : 0.0;
        in.cycleMagickaCost = costs.magicka;
        in.currentHealth = avOwner ? avOwner->GetActorValue(RE::ActorValue::kHealth) + PassiveRuntime::OverflowLife(*snap, player) : 0.0;
        in.cycleHealthCost = costs.health;
        in.timeBasedCost = snap->slotStats[*cycSlot].CostPerSecond();
        in.minChannelSec = g_config->minChannelSeconds;
        in.outroSec = computedOutroSec;

        Core::CycloneTickOutput out;
        auto phase = Core::CyclonePhase::Idle;
        {
            std::scoped_lock lock(g_mutex);
            out = g_machine.Tick(in);
            phase = g_machine.Phase();
        }

        if (avOwner && out.healthToConsume > 0.0) {
            const double cost = PassiveRuntime::SpendOverflow(*snap, player, out.healthToConsume);
            if (cost > 0.0) avOwner->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kDamage,
                RE::ActorValue::kHealth, -static_cast<float>(cost));
        }
        if (avOwner && out.consumeMagicka && out.magickaToConsume > 0.0) {
            CombatHooks::SpendMagicka(*avOwner, out.magickaToConsume);
        }

        if (out.startOar) {
            g_activeRightWeaponId = currentRightWeaponId;
            g_needVisualCleanup.store(false, std::memory_order_release);
            SkillMotion::Cancel(player);  // 다른 스킬이 옮기던 몸을 되돌린 뒤에 돌린다
            SetOarGate(player, 1.0f);
            // 프로토타입 2 검증: 길게 누르기 직전 먼저 시작된 일반 공격을 즉시 끊어 OAR 이동(사이클론) 자세로 전환한다.
            {
                const SendingScope scope;
                (void)player->NotifyAnimationGraph("attackStop");
            }
            if (auto* node = FindSpinNode(player)) {
                if (!g_spinActive) {
                    g_spinBase = node->local.rotate;
                    g_spinApplied = g_spinBase;
                }
                g_spinActive = true;
                g_spinRestorePending = false;
                g_spin.Start();
            }
        }

        if (phase == Core::CyclonePhase::Outro) {
            g_spin.Release();
        }
        if (g_spin.Settling()) {
            RunSpinDown(player, deltaSec);
        } else if (!gamePaused) {
            g_spin.Turn(out.spinRadiansDelta, deltaSec);
            ApplySpin(player);
            if (out.startOar) {
                if (g_view.scale > 0.0f) DropCycloneModels();  // 멈추는 중에 다시 돌면 앞 회전의 궤적을 지운다
                g_view = { .stance = StanceOf(player) };
            }
            const auto& stats = snap->slotStats[*cycSlot];
            g_view.element = g_autoTestElement ? g_autoTestElement : Core::TrailElement(stats.baseHitDamage);
            g_view.scale = CycloneRadius(stats) / ModelEffects::kModelRadius;
            if (g_view.sweep.Turn(out.spinRadiansDelta)) {
                const bool slow = out.spinRadiansDelta < Core::BladeSweep::kSlowTurnsPerSec * Core::CycloneSpin::kFullTurn * deltaSec;
                SoundEffects::Play(slow ? Core::SoundCue::CycloneWhooshSlow : Core::SoundCue::CycloneWhoosh,
                    player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ModelEffects::ChestHeight(*player) });
            }
            ShowCyclone(player, false);
        }

        for (std::uint32_t hit = 0; hit < out.areaHits; ++hit) {
            g_telAreaHitTicks.fetch_add(1, std::memory_order_relaxed);
            // One paid attack can hit several targets with both hands.
            const auto empowerment = snap->poe2Passives ? WarcryRuntime::TakeAttack(true, CombatHooks::CombatGeneration()) :
                Core::WarcryEmpowerment{};
            ExecuteCycloneAreaHit(player, *cycSlot, state, *snap, false, empowerment);
            if (snap->slotStats[*cycSlot].bothWeaponsHit) ExecuteCycloneAreaHit(player, *cycSlot, state, *snap, true, empowerment);
        }

        if (out.stopOar || out.ended) {
            g_activeRightWeaponId = 0;
            // 버튼을 떼거나 자원이 떨어져 끝난 회전은 남은 만큼 돌며 멈추고, 끊긴 회전은 바로 되돌린다.
            if (in.playerAllowed && !gamePaused) {
                g_spin.Release();
            } else {
                g_spin.Cut();
            }
            if (!g_spin.Settling() || !in.playerAllowed || gamePaused) {
                SetOarGate(player, 0.0f);
            }
            if (out.stopOar) {
                const SendingScope scope;
                (void)player->NotifyAnimationGraph("attackStop");
            }
        }
    }

    void CycloneRuntime::StopNowOnMainThread(RE::PlayerCharacter* player)
    {
        bool wasActive = false;
        {
            std::scoped_lock lock(g_mutex);
            wasActive = g_machine.ForceStop();
            g_rightHeld = false;
            g_leftHeld = false;
            g_autoTestHeld = false;
        }
        g_activeRightWeaponId = 0;
        // 불러오기나 메뉴가 회전을 끊고 다음 갱신에 맡겨 둔 정리도 여기서 끝낸다.
        if (!player) {
            return;
        }
        const bool pending = g_needVisualCleanup.exchange(false, std::memory_order_acq_rel);
        if (wasActive || pending) {
            SetOarGate(player, 0.0f);
            g_spin.Cut();
        }
        TryRestoreSpinNode(player);
        if (wasActive) {
            const SendingScope scope;
            (void)player->NotifyAnimationGraph("attackStop");
        }
    }

    bool CycloneRuntime::IsActive() noexcept
    {
        std::scoped_lock lock(g_mutex);
        return g_machine.IsActive();
    }

    bool CycloneRuntime::HoldsBody() noexcept
    {
        return g_spinActive || g_spinRestorePending || g_needVisualCleanup.load(std::memory_order_acquire) || IsActive();
    }

    bool CycloneRuntime::AttackButtonHeld(bool left)
    {
        std::scoped_lock lock(g_mutex);
        return (left ? g_leftHeld : g_rightHeld) && Clock::now() - (left ? g_lastLeftPressedAt : g_lastRightPressedAt) <= kInputTimeout;
    }

    bool CycloneRuntime::IsYieldingToFrenzy() noexcept
    {
        return g_yieldingToFrenzy.load(std::memory_order_acquire);
    }

    void CycloneRuntime::ForceRefreshYieldCheckOnMainThread(RE::PlayerCharacter* player)
    {
        g_lastYieldCheck = Clock::now();
        g_yieldingToFrenzy.store(ShouldYieldToFrenzy(player), std::memory_order_release);
    }

    CycloneTelemetry CycloneRuntime::GetTelemetry() noexcept
    {
        CycloneTelemetry t;
        t.areaHitTicks = g_telAreaHitTicks.load(std::memory_order_relaxed);
        t.dealDamageHits = g_telDealDamageHits.load(std::memory_order_relaxed);
        t.critHits = g_telCritHits.load(std::memory_order_relaxed);
        t.cocTriggers = g_telCocTriggers.load(std::memory_order_relaxed);
        t.cocExecutions = g_telCocExecutions.load(std::memory_order_relaxed);
        t.cocTargetsHit = g_telCocTargetsHit.load(std::memory_order_relaxed);
        t.staggersSwallowed = g_telStaggersSwallowed.load(std::memory_order_relaxed);
        t.staggersAborted = g_telStaggersAborted.load(std::memory_order_relaxed);
        t.resumed = g_telResumed.load(std::memory_order_relaxed);
        t.staminaWaived = g_telStaminaWaived.load(std::memory_order_relaxed);
        t.menuStops = g_telMenuStops.load(std::memory_order_relaxed);
        t.poseFollowed = CycloneClip::Followed();
        t.healthDealt = g_telHealthDealt.load(std::memory_order_relaxed);
        return t;
    }

    bool CycloneRuntime::TryStartForAutoTest(RE::PlayerCharacter* player)
    {
        if (!player) {
            return false;
        }
        {
            std::scoped_lock lock(g_mutex);
            g_autoTestHeld = true;
            g_rightHeld = true;
            g_rightHeldSec = 0.0f;
            g_lastRightPressedAt = Clock::now();
            g_lastPressedHand = HeldHand::Right;
        }
        (void)player->NotifyAnimationGraph("attackPowerStartInPlace");
        const bool active = IsActive();
        if (!active) {
            std::scoped_lock lock(g_mutex);
            g_autoTestHeld = false;
            g_rightHeld = false;
        }
        return active;
    }

    void CycloneRuntime::SetAutoTestLunge(bool keep)
    {
        g_autoTestLunge.store(keep, std::memory_order_relaxed);
    }

    void CycloneRuntime::SetAutoTestResume(bool off)
    {
        g_autoTestNoResume.store(off, std::memory_order_relaxed);
    }

    void CycloneRuntime::SetAutoTestHeld(bool held)
    {
        std::scoped_lock lock(g_mutex);
        g_autoTestHeld = held;
        if (held) {
            g_rightHeld = true;
            g_rightHeldSec = 0.0f;
            g_lastRightPressedAt = Clock::now();
            g_lastPressedHand = HeldHand::Right;
        } else {
            g_rightHeld = false;
            g_leftHeld = false;
        }
    }

    void CycloneRuntime::SetAutoTestElement(std::optional<Core::DamageType> element) { g_autoTestElement = element; }
}
