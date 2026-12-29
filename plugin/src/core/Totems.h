#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace SkyrimPoE::Core
{
    struct PassiveStatTotals;
    enum class DamageType : std::uint8_t;

    enum class TotemKind : std::uint8_t { Artillery, Siege, Mortar, Shockwave, Warrior, Effigy, Spell, Count };
    inline constexpr std::size_t kMaxTotems = 16;
    struct TotemPosition { float x{}, y{}, z{}; };
    [[nodiscard]] bool IsBallista(TotemKind kind) noexcept;
    [[nodiscard]] bool IsMeleeTotem(TotemKind kind) noexcept;
    [[nodiscard]] bool IsSpellTotem(TotemKind kind) noexcept;

    // The owner snapshot may outlive a placement. Keep actor handles and world references out of it.
    struct TotemOwnerBonuses
    {
        double attackSpeedPct{}, castSpeedPct{}, attackDamagePct{}, armourEvasionPct{}, areaPct{};
        double lifeRegenPct{}, maxElementalResist{}, coldResist{}, fireResist{}, lightningResist{}, chaosResist{};
        double fireGainPct{}, lightningGainPct{}, coldGainPct{}, igniteDurationRedPct{}, shockDurationRedPct{};
        double chillDurationRedPct{}, bootsArmourMorePct{}, incomingCritBonusRedPct{}, elementalArmourPct{};
        double immobilisedMorePct{}, gloryIncPct{}, dotIncPct{}, critChanceIncPct{};
        bool operator==(const TotemOwnerBonuses&) const = default;
        // Apply once to the working copy in ComputeSnapshot, never the persistent layer.
        void Apply(PassiveStatTotals& totals) const;
    };

    struct TotemPassives
    {
        double damagePct{}, lifePct{}, placementSpeedPct{}, placementRangePct{}, durationPct{}, areaPct{};
        double attackSpeedPct{}, castSpeedPct{}, skillSpeedMorePct{}, manaEfficiencyPct{}, costEfficiencyPct{};
        double ballistaDamagePct{}, ballistaSpeedPct{}, ballistaCritBonusPct{}, ballistaImmobilisationPct{};
        double physicalReductionPct{}, elementalResist{}, maxElementalResist{}, regenPct{}, redirectPct{};
        double rageOnPlace{}, damagePerRagePct{}, stunPerRagePct{}, meleeExplosionChancePct{}, meleeExplosionLifePct{};
        double recentSpeedPct{}, nearbyArmourEvasionPct{}, nearbyAttackDamagePct{}, deathDelay{};
        double extraLimit{}, extraBallista{}, extraMelee{};
        bool enabled{}, embankments{}, preventRecentDeath{}, manual{}, doubled{}, freePlacement{}, reserve{};
        TotemOwnerBonuses whilePresent{};
        [[nodiscard]] bool Bond() const noexcept { return doubled && freePlacement && reserve; }
        [[nodiscard]] int Limit(TotemKind kind) const noexcept;
        [[nodiscard]] double PlacementTime() const noexcept;
        [[nodiscard]] double PlacementRange() const noexcept;  // metres
        [[nodiscard]] double Duration() const noexcept;
        [[nodiscard]] double Interval(TotemKind kind) const noexcept;
        [[nodiscard]] double SkillCost(double base = 6.0) const noexcept;
        void Merge(const TotemPassives& source);
        void Describe(std::map<std::string, double>& result) const;
    };
    bool ParseTotemPassive(std::string_view line, PassiveStatTotals& out, bool keystone = false);
    [[nodiscard]] bool ValidTotemNode(std::span<const std::string> lines, bool keystone);

    // Only order, type, grace and range affect the stat panel. A paused tree
    // change must not require advancing the world or caching the old bonuses.
    struct TotemPresence
    {
        struct Slot
        {
            std::uint64_t id{};
            TotemKind kind{};
            bool alive{}, nearby{}, inAura{};
            bool operator==(const Slot&) const = default;
        };
        std::array<Slot, kMaxTotems> slots{};
        unsigned count{};
        bool recent{}, restoring{};
        bool operator==(const TotemPresence&) const = default;
        [[nodiscard]] std::span<const Slot> Active() const noexcept { return { slots.data(), count }; }
        [[nodiscard]] TotemOwnerBonuses Bonuses(const TotemPassives& p) const noexcept;
        // Returns the requested reservation after the type limits, before the Spirit limit.
        unsigned Reconcile(const TotemPassives& p, double budget) noexcept;
        [[nodiscard]] unsigned ReservedSpirit(const TotemPassives& p) const noexcept;
    };

    struct TotemEntry
    {
        std::uint64_t id{};  // runtime token. Restore always generates fresh tokens
        std::uint32_t owner{}, source{};
        TotemKind kind{};
        TotemPosition position{};
        double life{}, maxLife{}, remaining{}, mana{}, cooldown{}, age{}, grace{};
        double placementMana{};
        std::uint32_t spirit{};
        bool spentEndurance{};
        unsigned paidPower{}, paidEndurance{};
        [[nodiscard]] bool Alive() const noexcept { return life > 0.0; }
    };
    struct TotemPlacement
    {
        TotemKind kind{};
        std::uint32_t owner{}, source{};  // required for Spell, otherwise optional source
        TotemPosition position{};
        double distanceMetres{}, ownerMaxLife{}, mana{}, freeSpirit{}; // free AFTER all reservations
        unsigned endurance{};
        bool validGround{};
        unsigned power{};
    };
    // 설치를 시작하지 못한 까닭. 플레이어가 손쓸 수 있는 자원만 나눠 적는다.
    enum class TotemRefusal : std::uint8_t { None, Other, Mana, Charges, Spirit };
    struct TotemPlan
    {
        std::uint64_t token{}, replaceId{};
        double mana{}, seconds{};
        unsigned endurance{}, spirit{}, power{};
    };
    struct TotemShot
    {
        std::uint64_t id{};
        TotemKind kind{};
        std::uint32_t source{};
        TotemPosition origin{};
        static constexpr double baseFactor = 0.40;
        double increasedDamagePct{};
        double damageFactor{}, radiusMetres{}, rangeMetres{}, critBonusIncPct{}, immobilisationIncPct{}, stunIncPct{};
        double explosionChancePct{}, explosionLifePct{};
        bool damageOverTime{};
    };
    struct TotemSave
    {
        std::array<TotemEntry, kMaxTotems> entries{};
        std::uint32_t count{};
        double recentSeconds{};
    };

    // One ledger per owner. Runtime serialises access and owns world objects; compare by id, never array index.
    class TotemState
    {
    public:
        [[nodiscard]] std::span<const TotemEntry> Active() const noexcept { return { data_.entries.data(), data_.count }; }
        [[nodiscard]] const TotemEntry* Find(std::uint64_t id) const noexcept;
        [[nodiscard]] unsigned ReservedSpirit() const noexcept;
        [[nodiscard]] const TotemSave& Save() const noexcept { return data_; }
        // Budget excludes all OTHER reservations but includes this ledger's current reservations.
        // On success, restored[i] is the new id for saved.entries[i], or zero if the entry was evicted.
        bool Restore(const TotemSave& saved, const TotemPassives& p, std::uint32_t owner, double spiritBudget,
            std::array<std::uint64_t, kMaxTotems>* restored = nullptr);
        void Reconcile(const TotemPassives& p, double spiritBudget);
        void Reset() noexcept;
        bool Remove(std::uint64_t id) noexcept;
        [[nodiscard]] std::optional<TotemPlan> Prepare(const TotemPassives& p, const TotemPlacement& request,
            TotemRefusal* why = nullptr);
        // Revalidate before paying. Commit with the same pre-debit request after successful spawn/payment.
        [[nodiscard]] std::optional<TotemPlan> Revalidate(std::uint64_t token, const TotemPassives& p,
            const TotemPlacement& current) const;
        [[nodiscard]] bool CanCommit(std::uint64_t token, const TotemPassives& p, const TotemPlacement& current) const
        {
            return Revalidate(token, p, current).has_value();
        }
        [[nodiscard]] std::uint64_t Commit(std::uint64_t token, const TotemPassives& p,
            const TotemPlacement& current, bool spawnedAndPaid);
        void Cancel(std::uint64_t token) noexcept;
        void Advance(const TotemPassives& p, double seconds);
        [[nodiscard]] TotemPresence Presence(TotemPosition owner, double unitsPerMetre,
            double presenceMetres = 4.0) const noexcept;
        [[nodiscard]] TotemOwnerBonuses OwnerBonuses(const TotemPassives& p, TotemPosition owner,
            double unitsPerMetre, double presenceMetres = 4.0) const noexcept;
        // Hit/Redirect return damage absorbed. Redirect is an already mitigated hit, never a second resistance roll.
        double Hit(const TotemPassives& p, std::uint64_t id, double damage, DamageType type,
            double evasionPct = 0, double rollPct = 100);
        double Redirect(const TotemPassives& p, TotemPosition owner, double damage, bool isHit = true);
        // 0 is an automatic tick. A nonzero, monotonically increasing id is ONE successful direct shot.
        // Call once per totem, including targetless ones. False means no target/failed delivery; no cost or cooldown.
        [[nodiscard]] std::optional<TotemShot> Preview(const TotemPassives& p, std::uint64_t id,
            std::uint64_t directShot, double rage = 0) const;
        [[nodiscard]] std::optional<TotemShot> Fire(const TotemPassives& p, std::uint64_t id,
            std::uint64_t directShot, bool delivered, double rage = 0);
    private:
        TotemSave data_{};
        std::array<std::uint64_t, kMaxTotems> lastShots_{};
        std::uint64_t sequence_{}, latestShot_{};
        TotemPlan pending_{};
        TotemPlacement request_{};
        [[nodiscard]] std::optional<TotemPlan> Plan(const TotemPassives&, const TotemPlacement&, TotemRefusal* why = nullptr) const;
        double LoseLife(const TotemPassives&, TotemEntry&, double amount);
    };
}
