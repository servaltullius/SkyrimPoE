#pragma once

#include "core/AilmentSystem.h"
#include "core/WeaponClass.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>

namespace SkyrimPoE::Core
{
    class BowEnchantmentHits
    {
    public:
        static constexpr double kWindowSec = 0.25;
        using Apply = std::function<void(double weaponDamage, double projectileAilmentChanceIncPct)>;
        struct Delivery
        {
            Apply apply;
            double weaponDamage{}, projectileChance{};
        };
        using Effects = std::array<Delivery, 2>;
        enum class Status { Unrelated, Duplicate, Covered, WaitingForHit, Matched };
        struct Result
        {
            Status status{};
            std::uint32_t arrow{};
            Delivery delivery;
        };

        // B에서는 발사 때의 패시브만 보관한다. 실제 액터 적중 전에는 어느 표적의 후보도 아니다.
        void Launch(std::uint32_t arrow, SkyrimWeaponKind kind, std::uint32_t weapon, std::uint32_t enchantment,
            std::uint64_t epoch, double until, double projectileChance)
        {
            if (kind == SkyrimWeaponKind::Bow && arrow && weapon && enchantment)
                arrows_.insert_or_assign(arrow, Arrow{weapon, enchantment, epoch, until, projectileChance});
        }

        bool Contact(std::uint32_t arrow, std::uint32_t target, std::uint32_t weapon, std::uint32_t enchantment,
            std::uint64_t epoch, double now)
        {
            auto* hit = Touch(arrow, target, weapon, epoch, now);
            if (!hit) return false;
            hit->enchantment = enchantment;
            return true;
        }

        std::optional<Effects> Hit(std::uint32_t arrow, std::uint32_t target, std::uint32_t weapon, std::uint64_t epoch,
            double now, double damage, WeaponAilmentElements covered)
        {
            Arrow* hit = Touch(arrow, target, weapon, epoch, now);
            if (!hit) return std::nullopt;
            Effects effects{};
            if (!hit->damage) {
                hit->damage = damage;
                hit->covered = covered;
                for (std::size_t i = 0; i < kElements.size(); ++i) {
                    auto apply = std::move(hit->pending[i]);
                    if (apply && !covered.Includes(kElements[i]))
                        effects[i] = {std::move(apply), damage * covered.Left(kElements[i]), hit->projectileChance};
                }
            }
            return effects;
        }

        Result Effect(std::uint32_t target, std::uint32_t weapon, std::uint32_t enchantment,
            DamageType element, std::uint64_t epoch, double now, const Apply& apply)
        {
            if (!target || !enchantment || (element != DamageType::Cold && element != DamageType::Lightning)) return {};
            Arrow* latest{};
            std::uint32_t arrow{};
            for (auto& [id, hit] : arrows_) {
                if (hit.order && hit.target == target && hit.epoch == epoch && now <= hit.until && hit.enchantment == enchantment &&
                    (!weapon || weapon == hit.weapon) && (!latest || hit.order > latest->order)) {
                    latest = &hit;
                    arrow = id;
                }
            }
            if (!latest) return {};
            const auto i = element == DamageType::Cold ? 0 : 1;
            if (std::exchange(latest->taken[i], true)) return {Status::Duplicate, arrow};
            if (latest->covered.Includes(element)) return {Status::Covered, arrow};
            if (latest->damage) return {Status::Matched, arrow, {apply, *latest->damage * latest->covered.Left(element), latest->projectileChance}};
            latest->pending[i] = apply;
            return {Status::WaitingForHit, arrow};
        }

        void OtherWeaponHit(std::uint32_t target)
        {
            // 앞서 C에서 확정해 둔 효과는 그 화살의 늦은 HitData로 마무리할 수 있다.
            // 이제 도착하는 효과는 더 최근의 근접·석궁 적중이 받는다.
            for (auto& entry : arrows_)
                if (entry.second.target == target) entry.second.order = 0;
        }
        void Expire(double now, std::uint64_t epoch)
        {
            std::erase_if(arrows_, [&](const auto& entry) { return entry.second.epoch != epoch || now > entry.second.until; });
        }

    private:
        static constexpr std::array kElements{DamageType::Cold, DamageType::Lightning};
        struct Arrow
        {
            std::uint32_t weapon{}, enchantment{};
            std::uint64_t epoch{};
            double until{}, projectileChance{};
            std::uint32_t target{};
            std::uint64_t order{};
            std::optional<double> damage;
            WeaponAilmentElements covered{};
            std::array<bool, 2> taken{};
            std::array<Apply, 2> pending{};
        };
        std::unordered_map<std::uint32_t, Arrow> arrows_;
        std::uint64_t order_{};

        Arrow* Touch(std::uint32_t arrow, std::uint32_t target, std::uint32_t weapon, std::uint64_t epoch, double now)
        {
            auto it = arrows_.find(arrow);
            if (!target || it == arrows_.end()) return nullptr;
            auto& hit = it->second;
            if (hit.weapon != weapon || hit.epoch != epoch || now > hit.until || (hit.target && hit.target != target)) return nullptr;
            if (!hit.target) {
                hit.target = target;
                hit.order = ++order_;  // 한 주 갱신 안의 동시 적중도 마지막으로 닿은 화살이 우선한다.
                hit.until = now + kWindowSec;
            }
            return &hit;
        }
    };
}
