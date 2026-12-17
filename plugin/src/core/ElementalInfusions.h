#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace SkyrimPoE::Core
{
    enum class InfusionKind : std::uint8_t { Fire, Cold, Lightning, Verisium };

    class ElementalInfusions
    {
    public:
        static constexpr double kLifetimeSeconds = 20.0;
        static constexpr std::size_t kBaseMaximum = 3;
        // Indexed by requested effect; the stored value is the infusion that paid for it.
        using ConsumedInfusions = std::array<std::optional<InfusionKind>, 4>;

        [[nodiscard]] std::size_t Maximum() const noexcept { return maximum_; }

        // All timestamps use a single monotonic gameplay clock between resets.
        [[nodiscard]] bool Grant(InfusionKind kind, double now)
        {
            if (!std::isfinite(now)) return false;
            Expire(now);
            auto& infusions = expiresAt_[Index(kind)];
            if (infusions.size() >= maximum_) return false;
            infusions.push_back(now + kLifetimeSeconds);
            return true;
        }

        [[nodiscard]] std::size_t Count(InfusionKind kind, double now) noexcept
        {
            Expire(now);
            return expiresAt_[Index(kind)].size();
        }

        [[nodiscard]] std::optional<InfusionKind> Consume(InfusionKind wanted, double now) noexcept
        {
            return ConsumeForCast(std::span(&wanted, 1), now)[Index(wanted)];
        }

        // Call again for each repeat or reoccurrence. For equally eligible effects, the caller supplies
        // the substitution order; all requested native infusions are taken before substitutes.
        [[nodiscard]] ConsumedInfusions ConsumeForCast(std::span<const InfusionKind> wanted, double now) noexcept
        {
            ConsumedInfusions consumed{};
            if (!std::isfinite(now)) return consumed;
            Expire(now);
            for (const auto kind : wanted) {
                auto& payment = consumed[Index(kind)];
                if (!payment && Take(kind)) payment = kind;
            }
            for (const auto kind : wanted) {
                auto& payment = consumed[Index(kind)];
                if (kind != InfusionKind::Verisium && !payment && Take(InfusionKind::Verisium)) {
                    payment = InfusionKind::Verisium;
                }
            }
            return consumed;
        }

        void SetAdditionalMaximum(std::uint32_t additional, double now) noexcept
        {
            Expire(now);
            maximum_ = kBaseMaximum + static_cast<std::size_t>(additional);
            for (auto& infusions : expiresAt_) {
                if (infusions.size() > maximum_) {
                    const auto overflow = static_cast<std::ptrdiff_t>(infusions.size() - maximum_);
                    infusions.erase(infusions.begin(), infusions.begin() + overflow);
                }
            }
        }

        void Reset() noexcept
        {
            for (auto& infusions : expiresAt_) infusions.clear();
            maximum_ = kBaseMaximum;
        }

    private:
        [[nodiscard]] static constexpr std::size_t Index(InfusionKind kind) noexcept
        {
            return static_cast<std::size_t>(kind);
        }

        void Expire(double now) noexcept
        {
            if (!std::isfinite(now)) return;
            for (auto& infusions : expiresAt_) {
                std::erase_if(infusions, [now](double expiry) { return expiry <= now; });
            }
        }

        [[nodiscard]] bool Take(InfusionKind kind) noexcept
        {
            auto& infusions = expiresAt_[Index(kind)];
            if (infusions.empty()) return false;
            infusions.erase(infusions.begin());
            return true;
        }

        std::array<std::vector<double>, 4> expiresAt_{};
        std::size_t maximum_ = kBaseMaximum;
    };
}
