#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "core/BowShotState.h"

namespace RE
{
    class PlayerCharacter;
}

namespace SkyrimPoE::Runtime::BowShotRuntime
{
    void Install();
    [[nodiscard]] bool HooksInstalled() noexcept;
    // 불러오기·되돌리기는 다른 스레드에서 진행 중인 발사의 기록까지 무효화한다.
    void Reset();

    enum class Kind { Draw, Release, Graph, FireEnter, FireExit, Launch, BowShot, Impact, Gap,
        ArrowDamage, ChildLaunch, RetryLaunch, ShooterRestore, Cost, HitData };
    enum class Hit { Other, Actor, Terrain };
    struct Entry
    {
        Kind kind{};
        std::uint64_t shot{};  // 0이면 발사 문맥 없음
        std::uint64_t bound{};  // 능력치를 붙여 둔 발사의 번호. 0이면 엔진의 평범한 발사
        std::uint32_t actor{};
        std::uint32_t weapon{};
        std::uint32_t handle{};
        std::uint32_t target{};
        std::uint32_t thread{};
        bool mainThread{};
        bool arrow{};
        float power{};
        Hit hit{};
        std::string tag;
        double rawDamage{}, scaledDamage{}, typedDamage{}, amount{};
        Core::BowFlightKind flightKind = Core::BowFlightKind::Primary;
        bool critical{}, engineDamageBlocked{};
        std::uint32_t shooter{}, actorCause{}, aggressor{}, sourceRef{}, flags{};
        int site = -1;
        std::array<float, 3> origin{}, direction{};
    };

    // 주 갱신에서 탐침을 열고 닫는다. 각 시도 직전의 커서로 그 뒤 관찰만 읽는다.
    void Begin(RE::PlayerCharacter* player);
    void End(RE::PlayerCharacter* player);
    [[nodiscard]] std::uint64_t Cursor();
    [[nodiscard]] std::vector<Entry> EventsSince(std::uint64_t cursor);
    bool AttachChild(std::uint64_t shot, std::uint32_t handle, Core::BowArrowFlight flight);
    void RecordShooterRestore(std::uint32_t handle, std::uint32_t before, std::uint32_t shooter, std::uint32_t actorCause);
    void RecordDamage(std::uint32_t handle, std::uint32_t target, const Core::BowArrowHit* tracked,
        double raw, double scaled, bool critical, double typedDamage = 0.0);
    void RecordCost(double amount);
    std::uint32_t HitSource(RE::Actor* target, const RE::HitData& hit, std::uint64_t epoch) noexcept;
    void RecordHitData(std::size_t site, RE::Actor* target, const RE::HitData& hit, std::uint32_t handle, bool blocked) noexcept;
}
