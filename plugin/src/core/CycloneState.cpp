#include "core/CycloneState.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

namespace SkyrimPoE::Core
{
    namespace
    {
        char LowerAscii(char c) noexcept
        {
            return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }

        bool ContainsNoCase(std::string_view text, std::string_view needle) noexcept
        {
            const auto it = std::search(text.begin(), text.end(), needle.begin(), needle.end(),
                [](char a, char b) { return LowerAscii(a) == LowerAscii(b); });
            return it != text.end();
        }
    }

    double CycloneStateMachine::ComputeCyclePeriod(double weaponSpeed, double poeAttackSpeedMult) noexcept
    {
        const double w = (std::isfinite(weaponSpeed) && weaponSpeed > 0.0) ? weaponSpeed : 1.0;
        const double m = (std::isfinite(poeAttackSpeedMult) && poeAttackSpeedMult > 0.0) ? poeAttackSpeedMult : 3.0;
        const double hps = std::clamp(w * m, kMinHitsPerSec, kMaxHitsPerSec);
        return 1.0 / hps;
    }

    bool CycloneStateMachine::CanBeginFromPowerAttack(
        bool hasCycloneEquipped,
        bool yieldingToFrenzy,
        bool playerAllowed,
        double currentMagicka,
        double firstCycleCost,
        double currentHealth,
        double firstCycleHealthCost) const noexcept
    {
        if (phase_ != CyclonePhase::Idle) {
            return false;
        }
        if (!hasCycloneEquipped || yieldingToFrenzy || !playerAllowed) {
            return false;
        }
        const double cost = (std::isfinite(firstCycleCost) && firstCycleCost > 0.0) ? firstCycleCost : 0.0;
        // 결정 97, 122: 시작 이벤트에서는 두 자원 잔액만 읽고, 부족하면 원래 강공격 통과.
        return currentMagicka + 1e-6 >= cost &&
            (!(firstCycleHealthCost > 0.0) || currentHealth - firstCycleHealthCost >= 1.0);
    }

    bool CycloneStateMachine::TryBeginFromPowerAttack(
        bool hasCycloneEquipped,
        bool yieldingToFrenzy,
        bool playerAllowed,
        double currentMagicka,
        double firstCycleCost,
        double currentHealth,
        double firstCycleHealthCost)
    {
        if (!CanBeginFromPowerAttack(hasCycloneEquipped, yieldingToFrenzy, playerAllowed, currentMagicka, firstCycleCost,
                currentHealth, firstCycleHealthCost)) {
            return false;
        }

        phase_ = CyclonePhase::PendingStart;
        elapsedSec_ = 0.0;
        cycleElapsedSec_ = 0.0;
        hitFiredInCycle_ = false;
        outroRemainingSec_ = 0.0;
        return true;
    }

    CycloneStaggerDecision CycloneStateMachine::OnStaggerStart(double magnitude, double ignoreThreshold)
    {
        CycloneStaggerDecision dec;
        if (phase_ == CyclonePhase::Idle) {
            return dec;
        }
        const double mag = std::isfinite(magnitude) ? magnitude : 1.0;
        const double thresh = std::isfinite(ignoreThreshold) ? ignoreThreshold : 0.5;
        if (mag <= thresh) {
            // 결정 56: 한도 이하 경직은 삼키고 회전을 유지한다.
            dec.swallowEvent = true;
            return dec;
        }
        // 결정 150 ③: 한도 초과 경직은 통과시키면서 채널링을 즉시 종료한다.
        ForceStop();
        dec.swallowEvent = false;
        dec.abortedChannel = true;
        return dec;
    }

    bool CycloneStateMachine::ForceStop()
    {
        const bool wasActive = (phase_ != CyclonePhase::Idle);
        phase_ = CyclonePhase::Idle;
        paidPeriod_ = 0.0;
        elapsedSec_ = 0.0;
        cycleElapsedSec_ = 0.0;
        hitFiredInCycle_ = false;
        outroRemainingSec_ = 0.0;
        return wasActive;
    }

    CycloneTickOutput CycloneStateMachine::Tick(const CycloneTickInput& in)
    {
        CycloneTickOutput out;
        if (phase_ == CyclonePhase::Idle) {
            return out;
        }

        // 결정 150 ④: 메뉴/일시정지 진입 시 즉시 채널링 종료.
        if (in.gamePaused) {
            const bool hadOar = (phase_ == CyclonePhase::Channeling || phase_ == CyclonePhase::Outro);
            ForceStop();
            out.stopOar = hadOar;
            out.ended = true;
            out.endReason = "menu_or_paused";
            return out;
        }

        if (!in.playerAllowed) {
            const bool hadOar = (phase_ == CyclonePhase::Channeling || phase_ == CyclonePhase::Outro);
            ForceStop();
            out.stopOar = hadOar;
            out.ended = true;
            out.endReason = "player_disallowed";
            return out;
        }

        const double dt = (std::isfinite(in.deltaSec) && in.deltaSec > 0.0) ? std::min(in.deltaSec, in.timeBasedCost ? 0.25 : 0.1) : 0.0;
        const double nextPeriod = ComputeCyclePeriod(in.weaponSpeed, in.poeAttackSpeedMult);
        // A speed change cannot shorten or extend a rotation already paid for by time.
        const double period = paidPeriod_ > 0.0 ? paidPeriod_ : nextPeriod;
        const double cost = (std::isfinite(in.cycleMagickaCost) && in.cycleMagickaCost > 0.0) ? in.cycleMagickaCost : 0.0;
        const double healthCost = (std::isfinite(in.cycleHealthCost) && in.cycleHealthCost > 0.0) ? in.cycleHealthCost : 0.0;
        const bool sufficientHealth = healthCost == 0.0 || in.currentHealth - healthCost >= 1.0;
        const double turnsPerSec = std::clamp(1.0 / period, 0.5, 5.0);

        // 1. 결정 128: 첫 주 갱신에서 첫 주기 비용 차감 성공 시에만 OAR 켜고 채널링 시작.
        if (phase_ == CyclonePhase::PendingStart) {
            if (in.currentMagicka + 1e-6 < cost || !sufficientHealth) {
                ForceStop();
                out.ended = true;
                out.endReason = sufficientHealth ? "insufficient_magicka_on_start" : "insufficient_health_on_start";
                return out;
            }
            phase_ = CyclonePhase::Channeling;
            paidPeriod_ = in.timeBasedCost ? nextPeriod : 0.0;
            elapsedSec_ = 0.0;
            // 단일 주기 경과 시간으로 반 주기 타격·주기 종료 비용의 1:1 위상을 고정한다.
            cycleElapsedSec_ = 0.0;
            hitFiredInCycle_ = false;
            out.startOar = true;
            if (cost > 0.0) {
                out.consumeMagicka = true;
                out.magickaToConsume = cost;
            }
            out.healthToConsume = healthCost;
            out.spinRadiansDelta = kTwoPi * turnsPerSec * dt;
            return out;
        }

        // 2. 결정 150 ②: 마무리 구간(Outro)은 무비용·무타격으로 회전만 정리 후 종료.
        if (phase_ == CyclonePhase::Outro) {
            outroRemainingSec_ -= dt;
            out.spinRadiansDelta = kTwoPi * turnsPerSec * dt;
            if (outroRemainingSec_ <= 0.0) {
                ForceStop();
                out.stopOar = true;
                out.ended = true;
                out.endReason = "outro_complete";
            }
            return out;
        }

        // 3. 채널링 진행 중
        const double minimum = std::max(0.0, in.minChannelSec);
        const double tolerance = in.timeBasedCost ? 1e-12 : 0.0;
        const bool releasing = !in.buttonHeld && elapsedSec_ + dt + tolerance >= minimum;
        const double activeDt = releasing && in.timeBasedCost ? std::max(0.0, minimum - elapsedSec_) : dt;
        elapsedSec_ += activeDt;
        out.spinRadiansDelta = kTwoPi * turnsPerSec * activeDt;
        const auto release = [&]() {
            phase_ = CyclonePhase::Outro;
            outroRemainingSec_ = std::max(0.0, in.outroSec);
            if (outroRemainingSec_ <= 0.0) {
                ForceStop();
                out.stopOar = true;
                out.ended = true;
                out.endReason = "released";
            }
        };
        if (releasing && (!in.timeBasedCost || activeDt <= 0.0)) {
            release();
            return out;
        }

        // A slow frame can span five full 50 ms cycles. Retain each paid hit and
        // check remaining resources before buying another cycle in the same frame.
        cycleElapsedSec_ += activeDt;
        double activePeriod = period;
        for (;;) {
            if (!hitFiredInCycle_ && cycleElapsedSec_ + tolerance >= activePeriod * 0.5) {
                ++out.areaHits;
                hitFiredInCycle_ = true;
            }
            if (cycleElapsedSec_ + tolerance < activePeriod) break;

            // A release at the exact cycle boundary must not buy another rotation.
            if (releasing && cycleElapsedSec_ <= activePeriod + 1e-12) break;
            const bool lifeLeft = healthCost == 0.0 || in.currentHealth - out.healthToConsume - healthCost >= 1.0;
            if (in.currentMagicka + 1e-6 < out.magickaToConsume + cost || !lifeLeft) {
                ForceStop();
                out.stopOar = true;
                out.ended = true;
                out.endReason = lifeLeft ? "out_of_magicka" : "out_of_health";
                return out;
            }
            out.consumeMagicka = cost > 0.0;
            out.magickaToConsume += cost;
            out.healthToConsume += healthCost;
            cycleElapsedSec_ = std::max(0.0, cycleElapsedSec_ - activePeriod);
            hitFiredInCycle_ = false;
            if (!in.timeBasedCost) {
                // Legacy channels can fire at most once per update.
                cycleElapsedSec_ = std::fmod(cycleElapsedSec_, activePeriod);
                if (cycleElapsedSec_ >= activePeriod * 0.5) cycleElapsedSec_ = 0.0;
                paidPeriod_ = 0.0;
                break;
            }
            paidPeriod_ = activePeriod = nextPeriod;
        }
        if (releasing) release();
        return out;
    }

    bool CycloneStateMachine::IsAttackStartEvent(std::string_view eventName)
    {
        if (!ContainsNoCase(eventName, "attack")) {
            return false;
        }
        if (ContainsNoCase(eventName, "stop") || ContainsNoCase(eventName, "_end") || ContainsNoCase(eventName, "win")) {
            return false;
        }
        return ContainsNoCase(eventName, "start") || ContainsNoCase(eventName, "initiate");
    }

    bool CycloneStateMachine::IsPowerAttackStartEvent(std::string_view eventName)
    {
        return IsAttackStartEvent(eventName) && ContainsNoCase(eventName, "power");
    }

    bool CycloneStateMachine::IsStaggerStartEvent(std::string_view eventName)
    {
        // The player's own idle (PlayerStagger, Skyrim.esm 0F9928) sends StaggerPlayer. Everyone else gets staggerStart.
        return std::ranges::any_of(std::array<std::string_view, 2>{ "staggerstart", "staggerplayer" }, [&](std::string_view name) {
            return std::ranges::equal(eventName, name, {}, LowerAscii);
        });
    }
}
