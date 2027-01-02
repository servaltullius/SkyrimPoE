#pragma once

#include <vector>

#include "core/InputAssignment.h"
#include "core/NativeHitOrder.h"
#include "core/WeaponPassives.h"
#include "core/Warcries.h"
#include "core/StatEngine.h"
#include "core/AilmentSystem.h"
#include "core/PassiveStatParser.h"
#include "core/Types.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <memory>
#include <string_view>

namespace RE
{
    class Actor;
    class HitData;
}

namespace SkyrimPoE::Core
{
    class DataPack;
    class StatEngine;
    struct StatSnapshot;
    struct Config;
}

namespace SkyrimPoE::Runtime
{
    // P4b-4 R2(계획 12.4, 결정 320~322·393·395): 스킬 칸에 연결한 원본 일반 공격(`attack:MeleeStrike`)·강공격
    // (`attack:MeleeSlam`)에 보조 젬을 얹는다. 원래 모션·엔진 무기 피해는 그대로 두고 적중 피해에 보조 배율을 곱한다.
    //  - 공격 확정: 그래프 입력 `attackStart`(일격)·`attackPowerStart*`(내려찍기로 갱신)에서 손마다 하나를 묶는다.
    //  - 적중: `HitData`의 강공격 플래그로 일격·내려찍기를, 왼손 플래그로 손을 가른다. 확정분과 다르면 적중 쪽으로 다시 푼다.
    //  - 강공격 비용(결정 322): 시작 때 무기별로 마지막에 잰 엔진 비용으로 판정해 모자라면 그 공격은 원래 공격.
    //    엔진이 실제로 기력을 깎는 순간(공격 상태가 적중으로 넘어감)에 깎인 양 × (비용 배수 − 1)을 더 깎는다.
    //    효율로 비용이 줄면 같은 무기의 휘두르기 → 적중 전환 때 실제 지불한 차액만 돌려준다.
    //  - 묵직한 휘두르기의 공격 속도 10% 감소는 피해 × 0.9로 환산한다(결정 393).
    //  - 전쟁의 주먹(R3): 주기가 찼으면 다음 강공격이 조상 강화(피해 × 1.3, 여진 반경 +25%). 여진(결정 394): 강공격마다 첫 적중에서
    //    한 번 굴려, 그 적중 피해를 0.3초 뒤 때린 자리 반경 1.4m에 한 번 더 준다.
    namespace NativeAttackRuntime
    {
        void Initialize(const Core::DataPack* pack, Core::StatEngine* statEngine, const Core::Config* config);

        // 플레이어 그래프에 들어가는 이벤트(어느 스레드든). 원래 함수가 받아들였을 때만 부른다.
        void OnPlayerGraphEvent(std::string_view eventName);
        // Paid slams share passive counters with native power attacks, once per use.
        [[nodiscard]] Core::SlamSequence::Result TakeSlamBoost(const Core::StatSnapshot& stats,
            std::uint64_t generation, bool fissure, double supportInterval = 0.0);
        [[nodiscard]] Core::WarcryEmpowerment MeleeWarcry(const RE::HitData& hit, std::uint64_t generation);
        [[nodiscard]] double MeleeCritInc(const RE::HitData& hit, const Core::StatSnapshot& stats);

        // 이 적중이 스킬 칸에 연결한 원본 공격인지(결정 410). 연결한 공격만 패시브의 피해 증가를 받는다.
        struct AttackLink
        {
            bool connected = false;
            bool slam = false;
            bool noElemental = false;  // 보조 젬의 피해 유형 금지
            bool noChaos = false;
            Core::DamageTypeValues penetrationPct{};
            Core::SupportDamage supportDamage;
            float splashRadius{};
            double splashDamageMult = 1.0;
            std::shared_ptr<Core::StrikeSplash> splash{};
            Core::SkillAilmentModifiers splashModifiers{};
            Core::WarcryEmpowerment warcry{};
            double physicalDamageMult = 1.0;  // 보조 젬의 물리 피해 증폭. 무기 옵션의 원소 몫에는 붙지 않는다
            bool nativeAncestralFire{}, ancestralEcho{};
            std::uint32_t echoSword{};
            Core::NativeHitOrder hitOrder{};
        };
        void QueueSplash(RE::Actor* primary, const AttackLink& link, const Core::DamagePacket& attackDamage, bool critical,
            bool mace, bool offHand, std::shared_ptr<const Core::StatSnapshot> stats, std::uint64_t generation);

        // 플레이어가 공격자인 실제 무기 적중(주 스레드, 사이클론 제외). 엔진 피해에 곱할 배율을 돌려준다(연결 없으면 1).
        // 물리에만 붙는 배율은 link에 따로 담는다. critical은 엔진 치명타와 무기 옵션으로 더 굴린 치명타를 합친 결과다.
        [[nodiscard]] double PlayerWeaponHitMultiplier(RE::Actor* target, const RE::HitData& hit, bool critical,
            Core::SkillAilmentModifiers* modifiers = nullptr, AttackLink* link = nullptr,
            std::optional<std::uint64_t> generation = {});
        void GainReckoning(double amount, std::uint64_t generation, std::uint32_t caster = 0,
            std::uint32_t spell = 0, std::uint32_t effect = 0);
        void ConvertStrikeToPower(bool left);
        void ClearReckoning();

        // 주 갱신(주 스레드). 강공격 비용 추가 차감, 예약된 여진.
        void Tick(bool gamePaused);

        // ---- 세대 1 전령(R4, 결정 323·324·396·397) ----
        // 플레이어 무기 적중(근접·활·사이클론, 주 스레드). engineDamage는 보조 배율을 곱한 엔진 피해(전령 효과 피해의 기반),
        // lifeBefore는 이 적중 전 대상 생명, healthDamage는 우리 처리 뒤 생명 피해. 천둥 대기가 있으면 그 대상에 번개를 낸다.
        // connected면 전령 효과에 패시브의 공격 증가까지 붙는다(결정 410. 사이클론은 스킬 피해에 이미 들어 있어 아님).
        // 여진은 최초 타격 증가분을 따로 보관해 폭발 시 각 대상의 생명력으로 판정한다.
        // elementWeapon은 마법부여 원소 판정(결정 400)에 쓸 무기다. 사이클론은 자기 피해 유형으로 이미 판정하므로 0을 준다.
        void NoteWeaponHit(RE::Actor* target, double engineDamage, double lifeBefore, double healthDamage,
            std::uint32_t elementWeapon, Core::WeaponAilmentElements skillElements,
            std::uint32_t arrowHandle, std::uint64_t bowEpoch, bool axeHit, bool connected, double aftershockDamage,
            double openingExtra = 0.0, double openingLife = 0.0,
            const Core::DamagePacket* hitTypes = nullptr, const Core::MeleeDistanceDamage& distance = {}, const Core::NativeHitOrder& hitOrder = {});  // 여진도 최초 타격과 같은 유형으로 나눠 준다
        void NoteBowEnchantedArrow(std::uint32_t arrow, Core::SkyrimWeaponKind kind, std::uint32_t weapon,
            std::uint32_t enchantment, std::uint64_t epoch, std::optional<double> shotProjectileChance);
        void NoteBowEnchantmentContact(std::uint32_t arrow, std::uint32_t target, std::uint32_t weapon,
            std::uint32_t enchantment, std::uint64_t epoch);
        // 같은 표적에 방금 맞은 활 화살이 없으면 false. 호출자가 기존 근접·석궁 경로에서 짝짓는다.
        bool MatchBowEnchantment(std::uint32_t target, std::uint32_t weapon, std::uint32_t enchantment,
            Core::DamageType element, std::uint64_t epoch, const std::function<void(double, double)>& apply);
        // 결정 400: 마법부여 효과가 일어난 순간, 그 효과를 낸 무기(weaponId, 모르면 0)의 방금 적중이 준 생명 피해를 돌려준다.
        // 적중마다 원소별로 한 번만 돌려준다(효과가 여러 개이거나 지속 시간이 있어도 한 번). 세대 0이면 없음.
        struct ElementContact
        {
            double damage{};
            Core::NativeHitOrder order;
        };
        [[nodiscard]] std::optional<ElementContact> TakeWeaponHitForElement(std::uint32_t targetId, Core::DamageType element, std::uint32_t weaponId);
        // 무기 적중이 아닌 플레이어 피해(DLL 직접·원본 주문·지속 피해). 전령 효과가 낸 피해는 전령 효과로 기록된다.
        void NoteSecondaryAttack(RE::FormID targetId, double lifeBefore, double healthDamage);
        // 마지막으로 준 피해가 그때 남은 생명력을 다 깎는 값이었는지. 엔진이 처치를 알리기 전에 누가 쓰러뜨렸는지 가른다.
        [[nodiscard]] bool LastDamageWasLethal(RE::FormID targetId);
        void NoteOtherDamage(RE::FormID targetId, bool damageOverTime);
        // 사망 시작(TESDeathEvent dead=false, 결정타 시점). 죽는 동작이 끝나는 사망 확정(dead=true)은 몇 초 늦을 수 있어, 결정타 출처·
        // 초과 피해·동결·감전·위치를 이때 묶는다. 전령이 발동할 수 있는 처치면 주 갱신에서 부를 함수를 돌려준다(아니면 빈 함수).
        [[nodiscard]] std::function<void()> PrepareKillEffects(RE::Actor* victim, bool killedByPlayer = true);

        // 스킬 탭 표시용(R1): 원본 공격이 든 칸이 자기 입력(일반 공격·강공격)을 지금 맡고 있는지.
        struct AttackSlotView
        {
            Core::SkillInputSlot input = Core::SkillInputSlot::NormalAttack;
            bool resolved = false;          // 그 입력이 지금 이 칸으로 풀림
            bool assigned = false;          // 사용자가 이 칸을 직접 배정함
            bool sneakSnipe = false;        // 기본 칸을 바꾸지 않고 은신할 때 이 저격을 쓴다
            bool weaponMismatch = false;    // 이 칸으로 풀리지만 든 무기가 맞지 않아 원래 공격으로 나감
            bool cycloneFirst = false;      // 강공격 칸인데 사이클론 칸이 강공격 누르기를 맡아 대신 나감
            int resolvedSlot = -1;          // 그 입력을 맡은 칸(없으면 -1)
            int candidates = 0;             // 그 입력을 맡을 수 있는 칸 수(2 이상이면 고를 수 있음)
            Core::InputReadiness readiness = Core::InputReadiness::Ready;
        };
        [[nodiscard]] std::optional<AttackSlotView> DescribeAttackSlot(const PersistentState& state, std::size_t slotIndex,
            const Core::StatSnapshot* stats = nullptr);

        // 스킬 탭 표시용: 세이브를 불러온 뒤 발동한 횟수(저장하지 않음).
        struct TriggerCounts
        {
            std::uint32_t ice = 0;
            std::uint32_t ash = 0;
            std::uint32_t thunder = 0;     // 감전된 적을 처치해 번개 대기를 얻은 횟수
            std::uint32_t plague = 0;      // 중독된 적의 무기 처치에서 전파를 시도한 횟수
            std::uint32_t aftershock = 0;
            std::uint32_t ancestral = 0;
        };
        [[nodiscard]] TriggerCounts GetTriggerCounts();
        [[nodiscard]] double AncestralWait(std::uint64_t binding);

        // 스킬 칸이 바뀐 직후. 끈 전령이나 구성이 바뀐 전령이 남긴 번개 대기를 버린다. 멈춘 화면에서 껐다 켜도 남지 않는다.
        void SyncHeralds();

        // 되돌리기·로드: 확정분·비용 대기·무기별 비용 기록을 비운다.
        void Reset();

        // ---- AutoTest 전용 ----
        // 여진 확률을 무시하고 항상(true) 터뜨린다. 여진 보조가 없는 칸에는 영향이 없다.
        void SetAftershockAlwaysForTest(bool always) noexcept;
        void SetAftershockRollForTest(std::optional<double> rollPct) noexcept;
        struct DiagnosticsForTest
        {
            std::uint64_t boostedHits = 0;      // 직접 배율 또는 속성별 피해 보정이 있는 적중 수
            std::uint64_t plainHits = 0;        // 연결이 없거나 배율 1인 근접 적중 수
            double lastMultiplier = 1.0;
            Core::SupportDamage lastSupportDamage;
            int lastInput = -1;                 // Core::SkillInputSlot
            int lastSlot = -1;
            std::vector<int> hitSlots;  // 타격마다 맡은 칸
            float lastEngineCost = 0.0f;        // 마지막으로 잰 엔진 강공격 기력
            float lastExtraStamina = 0.0f;      // 그때 더 깎은 기력
            std::uint64_t unaffordableAttacks = 0;
            std::uint64_t boostedSlams = 0;     // 조상 강화가 붙은 강공격 수
            bool lastSlamBoosted = false;       // 마지막 강공격 적중에 조상 강화가 붙었는지
            std::uint64_t aftershocks = 0;      // 터진 여진 수
            std::uint64_t aftershockTargets = 0;  // 마지막 여진이 맞힌 대상 수
            float aftershockDamage = 0.0f;      // 마지막 여진 피해(그 적중의 엔진 피해)
            float aftershockRadius = 0.0f;
            std::uint64_t iceBursts = 0;
            std::uint64_t ashIgnites = 0;       // 재의 전령이 발동한 처치 수
            std::uint64_t ashTargets = 0;       // 마지막 재의 전령이 실제로 점화를 건 대상 수
            float ashOriginX = 0.0f;            // 마지막 재의 전령 중심(결정타 순간의 위치)
            float ashOriginY = 0.0f;
            std::uint64_t thunderBolts = 0;
            int thunderPending = 0;
            int lastKillSource = -1;            // Core::KillSource
            std::uint64_t weaponElementHits = 0;  // 마법부여 원소 판정에 쓴 무기 적중 수
            std::uint64_t weaponElementMatched = 0;  // 그중 효과를 낸 무기까지 알고 짝지은 수
            double weaponElementDamage = 0.0;     // 마지막으로 쓴 생명 피해
        };
        [[nodiscard]] DiagnosticsForTest GetDiagnosticsForTest();
        void ResetDiagnosticsForTest();
    }
}
