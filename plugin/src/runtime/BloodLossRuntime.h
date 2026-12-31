#pragma once

#include <RE/B/BSPointerHandle.h>

#include <cstdint>

namespace RE { class HitData; }

namespace SkyrimPoE::Core
{
    class StatEngine;
    class DataPack;
    struct MonsterIncomingResult;
}

namespace SkyrimPoE::Runtime
{
    class BloodLossRuntime
    {
    public:
        static void Initialize(Core::StatEngine* engine, const Core::DataPack* pack);
        static void Update();
        static void Reset();
        [[nodiscard]] static double AmountForTest(std::uint32_t actorId);
        static void Forget(std::uint32_t actorId);
        // Both are expressed in actual Skyrim health lost. The death event can run
        // synchronously before the active health observation has left its scope.
        [[nodiscard]] static double AtDeath(RE::Actor* actor, std::uint64_t generation);
        [[nodiscard]] static double Consume(RE::Actor* actor, double percent, std::uint64_t generation);

        struct Damage
        {
            Damage() = default;
            Damage(const Core::MonsterIncomingResult& result, bool dot, std::uint64_t generation, bool observeChaos = false) noexcept;

            std::uint64_t generation{};
            double physicalFraction{};
            // Native damage is observed after the engine writes health. Direct skills observe their own loss.
            double chaosFraction{}, maxHealthLoss{};
            bool damageOverTime{};
            bool playerDamage{};
        };

        // The engine may copy HitData and apply the copy at the existing task-queue site.
        [[nodiscard]] static Damage RouteHit(RE::Actor* target, const RE::HitData* hit, bool taskQueue,
            Damage incoming) noexcept;

        // Surround the original engine call. No assumed damage from attempted hits or ES.
        class Observation
        {
        public:
            Observation(RE::Actor* target, const Damage& damage) noexcept;
            ~Observation() noexcept;
            Observation(const Observation&) = delete;
            Observation& operator=(const Observation&) = delete;
            static void Confirm(RE::Actor* target, float healthDamage) noexcept;

        private:
            friend class BloodLossRuntime;
            void Sample(RE::Actor* target, bool finish);

            Observation* previous_{};
            Observation* outer_{};
            RE::ActorHandle handle_;
            std::uint32_t id_{};
            std::uint64_t serial_{};
            double before_{};
            double confirmedLoss_{};
            bool lethal_{};
            Damage damage_;
        };
    };
}
