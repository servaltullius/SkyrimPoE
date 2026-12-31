#pragma once

#include "core/DataPack.h"
#include "core/StatEngine.h"
#include "core/Types.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <vector>

namespace SkyrimPoE::Core
{
    // 방향 C (결정 296): 스카이림 원본 주문·전투 행동을 9칸 스킬 슬롯에 직접 바인딩한다.
    // 저장 키는 기존 SkillSlot::gem.gemId(CORE v4 문자열)에 "spell:<Plugin>|<6Hex>" 형식으로 기록한다.
    inline constexpr std::string_view kNativeSpellPrefix = "spell:";
    inline constexpr std::string_view kNativeAttackPrefix = "attack:";
    enum class NativeAttackKind : std::uint8_t { MeleeStrike, MeleeSlam, BowShot };

    // 기본값은 생성 표의 준비 상태를 사용한다.
    using GemReadyCheck = std::function<bool(std::string_view)>;

    struct ParsedSpellKey
    {
        std::string pluginName;
        std::uint32_t localFormId = 0;
    };

    // 원본 주문의 전달 방식(스카이림 SpellItem::data.delivery와 같은 순서)
    enum class NativeDelivery : std::uint8_t { Self, Touch, Aimed, TargetActor, TargetLocation, Unknown };
    // 주 효과 투사체의 종류(BGSProjectileData::Type)
    enum class NativeProjectileKind : std::uint8_t { None, Missile, Lobber, Beam, Flame, Cone, Barrier, Arrow };

    // 메타 젬이 이 원본 주문을 발동할 수단(P4b-3 F1·결정 305)
    enum class NativeMetaDelivery : std::uint8_t
    {
        AimedProjectile,  // 조준 Missile·Beam: 복제 발사(Projectile::Launch + power)
        SelfCast,         // 자기 대상(자기 중심 폭발·위험 지대·강화·치유): 즉시 시전 + 효과 값
        Unverified,       // 지면 대상·대상 지정·접촉·망토 등 게임으로 확인하지 못한 갈래(결정 305로 확인 전까지 막음)
    };

    struct NativeSpellDescriptor
    {
        std::string bindingId;      // "spell:Skyrim.esm|01C789"
        std::string displayName;    // "화염구"
        std::string schoolName;     // "파괴마법" 등
        bool hasDamage = false;
        bool isProjectile = false;  // 주 효과 투사체가 Missile(투척형·광선은 projectileKind로 구분)
        bool isArea = false;        // 효과 Area > 0 또는 투사체 Explosion 보유
        bool isRepeatable = false;  // FireAndForget (Concentration 아님)
        bool isFire = false;
        bool isCold = false;
        bool isLightning = false;
        bool isChaos = false;  // 독·질병 저항으로 막는 피해
        double baseChargeTime = 0.5;
        double baseCost = 0.0;
        NativeDelivery delivery = NativeDelivery::Unknown;
        NativeProjectileKind projectileKind = NativeProjectileKind::None;
        bool hasCloak = false;   // 효과 원형 Cloak(피해는 연결 주문이 줌)
        bool hasHazard = false;  // 효과 원형 SpawnHazard(피해는 위험 지대의 주문이 줌)
        bool powerAffectsMagnitude = false;  // 주 효과의 PowerAffectsMagnitude: 투사체 세기(power)가 효과 크기에 곱해짐
    };

    // 메타 젬에 담긴 원본 주문의 발동 수단을 고른다. 집중 주문 거름은 Triggerable(InferNativeSpellSkillTypes)이 맡는다.
    [[nodiscard]] NativeMetaDelivery ClassifyNativeMetaDelivery(const NativeSpellDescriptor& desc) noexcept;
    // 권능의 대가를 그 시전이 쏜 엔진 투사체의 세기(power)에 실을 수 있는 주문. 세기가 피해에 닿는 것을 게임에서 잰
    // 종류(미사일, 룬 같은 투척형, 광선)만 고른다. 나머지는 주문에 건 배율을 다음 시전까지 둔다.
    [[nodiscard]] bool NativeShotCarriesPower(const NativeSpellDescriptor& desc) noexcept;

    struct NativeSupportEvalRow
    {
        std::size_t socketIndex = 0;
        std::string gemId;
        bool applied = false;
        std::string reason;
    };

    inline constexpr std::int32_t kMaxAdditionalProjectiles = 12;
    inline constexpr std::int32_t kMaxPierceCount = 100;

    // The 1.0 tree and Slam support contribute to one roll on the first power-attack hit.
    [[nodiscard]] unsigned SlamAftershockCount(const PassiveStatTotals& passives, bool mace,
        double supportChancePct, double rollPct, bool empowered = false) noexcept;

    struct NativeAttackAugmentStats
    {
        SupportDamage supportDamage;
        double physicalDamageMult = 1.0;
        double attackSpeedMult = 1.0;
        double costMult = 1.0;
        bool dealNoElemental = false;
        bool dealNoChaos = false;
        double aftershockChancePct = 0.0;
        double poisonChancePct = 0.0;
        HeavyStunCharges heavyStunCharges;
        double ancestralBoostIntervalSec = 0.0;
        double ancestralBoostDamageMult = 1.0;
        double ancestralBoostAreaIncPct = 0.0;
        double hitDamageMult = 1.0;
        double critChanceMult = 1.0;
        double critBonusMult = 1.0;
        double areaMult = 1.0;       // 보조만 반영한 범위 반경 배율. 화면의 보조 수치에 쓴다
        double areaIncPct = 0.0;     // 패시브·장비의 증가와 더할 보조의 증가
        double areaMoreMult = 1.0;
        double areaDamageMult = 1.0;
        bool elementalPenetration = false;
        DamageTypeValues penetrationPct{};
        std::uint8_t additionalProjectiles = 0;
        std::uint8_t pierceCount = 0;
        double pierceChancePct = 0.0;  // 확정 관통을 제외한 확률
        double piercedEnemyDamageMult = 1.0;
        bool forkEnabled = false;
        double afterChainDamageMult = 1.0;
        double forkedDamageMult = 1.0;
        std::uint8_t chainCount = 0;
        std::vector<NativeSupportEvalRow> supportRows;

        // 활 스킬이 따로 일으키는 범위 효과의 반경 배율. 증가끼리는 먼저 더하고 보조의 증폭을 곱한다.
        [[nodiscard]] double AttackRadiusMultiplier(const StatSnapshot& stats) const noexcept
        {
            return std::sqrt(stats.AttackAreaMultiplier(areaIncPct) * std::max(0.0, areaMoreMult));
        }
    };

    enum class NativeSpellPayment : std::uint8_t { Hand, Meta };

    // 손 시전에서 엔진은 기본 매지카를 직접 뺀다. 집중은 초당 소모를 그대로 두고,
    // 일회성 시전은 기존 차액 예약 기준(1% 초과)을 계산·미리보기에도 같이 쓴다.
    [[nodiscard]] inline double NativeHandCostMultiplier(double factor, bool fireAndForget) noexcept
    {
        return fireAndForget && std::isfinite(factor) && factor > 1.01 ? std::min(factor, 4.0) : 1.0;
    }

    struct NativeSpellAugmentStats
    {
        double poisonChancePct = 0.0;
        HeavyStunCharges heavyStunCharges;
        bool cannotPoison = false;
        bool valid = false;
        std::uint8_t slotIndex = 0;
        std::string bindingId;

        double damageMult = 1.0;          // 원본 스카이림 주문 피해에 곱하는 PoE 보조 배율
        double areaDamageMult = 1.0;      // 범위 피해 추가 배율
        double critChancePct = 5.0;       // PoE 치명타 확률(%)
        double critDamageBonusPct = 50.0; // PoE 치명타 추가 피해(%)
        bool cannotCrit = false;

        std::array<double, static_cast<std::size_t>(DamageType::Count)> penetrationPct{};

        std::uint8_t additionalProjectiles = 0;
        std::uint8_t pierceCount = 0;
        double pierceChancePct = 0.0;
        double piercedEnemyDamageMult = 1.0;
        bool forkEnabled = false;
        double afterChainDamageMult = 1.0;
        double forkedDamageMult = 1.0;
        std::uint8_t chainCount = 0;

        std::uint8_t echoCascades = 0;
        double echoedAreaMult = 1.0;
        bool isSealedSkill = false;
        std::uint8_t maxSeals = 0;
        double sealGainIntervalSec = 1.0;
        std::uint8_t repeatsPerBrokenSeal = 0;
        double repeatDamageMult = 1.0;

        double castSpeedMult = 1.0;
        double castSpeedIncPct = 0.0;   // castSpeedMult를 이루는 보조의 증가와 증폭. 패시브의 시전 속도는 시전할 때 더한다(결정 410)
        double castSpeedMoreMult = 1.0;
        double areaMult = 1.0;
        double manaCostMult = 1.0;
        bool manaCostFloor{};  // 원본 기본 비용이나 집중의 연속 소모 때문에 배율을 그대로 쓸 수 없음
        NativeHitKind hitKind{};  // 보조 젬 호환 판정과 같은 태그로 정한 적중의 성격(결정 410)

        std::vector<NativeSupportEvalRow> supportRows;
    };

    [[nodiscard]] bool IsNativeSpellId(std::string_view gemId) noexcept;
    [[nodiscard]] bool IsNativeAttackId(std::string_view gemId) noexcept;
    [[nodiscard]] bool IsNativeBindingId(std::string_view gemId) noexcept;
    [[nodiscard]] std::optional<NativeAttackKind> ParseAttackBindingId(std::string_view bindingId) noexcept;
    [[nodiscard]] std::string_view FormatAttackBindingId(NativeAttackKind kind) noexcept;
    [[nodiscard]] std::unordered_set<std::string> InferNativeAttackSkillTypes(NativeAttackKind kind);
    [[nodiscard]] NativeAttackAugmentStats ComputeNativeAttackAugment(
        const SkillSlot& slot, const DataPack& pack, std::uint32_t generation = 1,
        const GemReadyCheck& readyOverride = {}, const StatSnapshot* requirements = nullptr, bool usedByClone = false);
    [[nodiscard]] std::string FormatSpellBindingId(std::string_view pluginName, std::uint32_t localFormId);
    [[nodiscard]] std::optional<ParsedSpellKey> ParseSpellBindingId(std::string_view bindingId);

    // 스카이림 SpellItem 속성에서 PoE2 보조·메타 소켓 호환성 판정용 스킬 타입 집합을 추론한다.
    [[nodiscard]] std::unordered_set<std::string> InferNativeSpellSkillTypes(const NativeSpellDescriptor& desc);

    [[nodiscard]] DamageType NativeSpellElement(const NativeSpellDescriptor& desc) noexcept;  // 유형이 없으면 Count
    // 유형이 없는(Count) 주문은 세 원소의 증가를 고르게 받는다.
    [[nodiscard]] DamagePacket NativeSpellBasePacket(DamageType type, double damage) noexcept;

    struct NativeSpellCritical
    {
        double chancePct = 0.0;
        double bonusPct = 0.0;
    };
    // 보조 젬과 패시브를 합친 연결한 원본 주문의 치명타(결정 410). stats가 없으면 보조 젬만 본다.
    [[nodiscard]] NativeSpellCritical ResolveNativeSpellCritical(const NativeSpellAugmentStats& aug, const StatSnapshot* stats) noexcept;
    [[nodiscard]] TargetCriticalBonus NativeSpellTargetCritical(const NativeSpellAugmentStats& aug,
        const StatSnapshot& stats) noexcept;
    // weaponBonusPct: 때린 무기의 치명타 피해 보너스 옵션.
    [[nodiscard]] TargetCriticalBonus EngineWeaponTargetCritical(const StatSnapshot& stats, bool bow, double weaponBonusPct = 0.0) noexcept;

    // 원본 타격의 치명타는 엔진이 정한다. 노드와 무기 옵션은 그 피해를 키우거나, 치명타가 아닐 때 한 번 더 굴린다.
    struct NativeCritical
    {
        double chancePct = 0.0;        // 더 굴리는 확률
        double engineDamageMult = 1.0;  // 엔진 치명타에 곱한다
        double addedDamageMult = 1.0;   // 더 굴려 나온 치명타에 곱한다
    };
    [[nodiscard]] NativeCritical NativeWeaponCritical(const StatSnapshot& stats, const WeaponLocalStats& weapon,
        const PassiveWeaponStats* nodes, double chanceIncPct = 0.0, double linkedCritIncPct = 0.0,
        bool twoHandMelee = false) noexcept;

    void ApplyLinkedAttackBonuses(NativeAttackAugmentStats& aug, const SkillSlot& slot,
        const DataPack& pack, const StatSnapshot& snap, bool melee, bool offHand = false) noexcept;

    // 화면 표시용: base의 유형 비율대로 평균한 패시브의 피해 증가 배율.
    [[nodiscard]] double NativeIncreaseMult(const DamagePacket& base, const StatSnapshot* stats, const NativeHitKind& kind) noexcept;

    // 보조 젬과 패시브의 시전 속도를 합친 배율.
    [[nodiscard]] double NativeCastSpeedMult(const NativeSpellAugmentStats& aug, const StatSnapshot* stats, DamageType type) noexcept;

    // 원본 주문 투사체·반복 시전 한 번에 실어 보내는 피해 배율(결정 297). 투사체는 Projectile::LaunchData.power,
    // 투사체가 아닌 반복 시전은 CastSpellImmediate의 effectiveness로 보낸다. 촉발 반복만 반복 피해 배율을 받는다(메아리는 받지 않음, 세대 1과 같음).
    // 갈래·관통 뒤 규칙은 ProjectileHitDamageMultiplier. 결과는 [0.01, 10]으로 묶는다.
    [[nodiscard]] double NativeShotDamageScale(
        const NativeSpellAugmentStats& aug, bool forkedProjectile, bool piercedBefore, bool sealRepeat) noexcept;
    // 같은 규칙을 배율 값으로(발사 때 칸의 배율을 투사체에 담아 두고 재발사 때 쓴다).
    [[nodiscard]] double NativeShotDamageScale(double forkedDamageMult, double piercedEnemyDamageMult, double repeatDamageMult,
        bool forkedProjectile, bool piercedBefore, bool sealRepeat) noexcept;

    // 원본 주문 칸에서 범위 크기 보조(범위 확대·범위 집중의 범위·메아리 범위)가 계산상 무언가를 바꾸는지.
    // 원본 폭발 폼은 공유라 바꾸지 않으므로 이 효과는 적용되지 않는다(결정 297). UI가 "적용 안 됨"으로 알린다.
    [[nodiscard]] bool NativeAreaSizeSupportIgnored(const NativeSpellAugmentStats& aug) noexcept;

    // 바인딩된 스카이림 주문 슬롯에 꽂힌 PoE2 보조 젬들의 합산 증폭 스탯을 계산한다.
    [[nodiscard]] NativeSpellAugmentStats ComputeNativeSpellAugment(
        const SkillSlot& slot,
        const NativeSpellDescriptor& desc,
        const DataPack& pack,
        const StatSnapshot* snap,
        bool enforceRequirements,
        std::uint32_t generation = 1,
        NativeSpellPayment payment = NativeSpellPayment::Hand);
}
