#pragma once

#include "core/GemForms.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace SkyrimPoE::Core
{
    // A10: 세대 1 G1 시점 독립 기대 시작 물건 표의 단일 출처(생산 코드 ReadyStarterContent/StarterForms와 분리).
    struct Gen1StarterExpectation
    {
        std::string_view contentId;
        std::uint32_t localFormId = 0;
        std::int32_t count = 1;
    };

    // 독립 기대표: 생산 표(ReadyStarterContent)와 따로 적고, 지급 순서(FormID 순)대로 둔다.
    // P4b-1(결정 281): Archmage를 ready로 켜면서 추가. P4b-2: 주문 6종·주문 보조 14종. P4b-3: 메타 2종·버프 3종.
    // P4b-4: 전령 3종·근접 보조 5종·사이클론 (FormID는 data/poe2/gem-bundle.json의 form).
    // P4b-5: 활 젬 3종. 이전 STRT에 있는 나머지 36종은 다시 지급하지 않는다.
    inline constexpr std::array<Gen1StarterExpectation, 50> kGen1StarterExpectations{{
        { "gem.Cyclone", 0x000814u, 1 },
        { "gem.IceNova", 0x000816u, 1 },
        { "gem.Fireball", 0x00087Du, 1 },
        { "gem.Arc", 0x00087Fu, 1 },
        { "gem.Spark", 0x000880u, 1 },
        { "sup.Fork", 0x000883u, 1 },
        { "sup.SpellEcho", 0x000885u, 1 },
        { "gem.HeraldOfIce", 0x00088Du, 1 },
        { "gem.HeraldOfAsh", 0x00088Eu, 1 },
        { "gem.FrostBolt", 0x0008C0u, 1 },
        { "gem.FrostDarts", 0x0008C1u, 1 },
        { "gem.BallLightning", 0x0008C2u, 1 },
        { "gem.LightningArrow", 0x0008C7u, 1 },
        { "gem.IceShot", 0x0008C8u, 1 },
        { "gem.PoisonBurstArrow", 0x0008C9u, 1 },
        { "gem.Archmage", 0x0008CAu, 1 },
        { "gem.IronWard", 0x0008CBu, 1 },
        { "gem.ArcticArmour", 0x0008CCu, 1 },
        { "gem.TimeOfNeed", 0x0008CDu, 1 },
        { "gem.HeraldOfThunder", 0x0008CEu, 1 },
        { "gem.CastOnCriticalStrike", 0x0008CFu, 1 },
        { "gem.CastOnElementalAilment", 0x0008D0u, 1 },
        { "sup.Multishot1", 0x0008D1u, 1 },
        { "sup.Chain1", 0x0008D2u, 1 },
        { "sup.Pierce1", 0x0008D3u, 1 },
        { "sup.Unleash", 0x0008D4u, 1 },
        { "sup.ControlledDestruction", 0x0008D5u, 1 },
        { "sup.MagnifiedArea1", 0x0008D6u, 1 },
        { "sup.ConcentratedArea", 0x0008D7u, 1 },
        { "sup.PinpointCritical", 0x0008D8u, 1 },
        { "sup.Brutality1", 0x0008D9u, 1 },
        { "sup.HeavySwing", 0x0008DAu, 1 },
        { "sup.FirePenetration1", 0x0008DBu, 1 },
        { "sup.ColdPenetration", 0x0008DCu, 1 },
        { "sup.LightningPenetration", 0x0008DDu, 1 },
        { "sup.DeadlyHerald", 0x0008DEu, 1 },
        { "sup.Aftershock1", 0x0008DFu, 1 },
        { "sup.FistOfWar1", 0x0008E0u, 1 },
        { "sup.RapidCasting1", 0x0008E1u, 1 },
        { "sup.Multishot2", 0x00093Au, 1 },
        { "sup.Pierce2", 0x00093Bu, 1 },
        { "sup.Aftershock2", 0x00093Cu, 1 },
        { "sup.RapidCasting2", 0x00093Du, 1 },
        { "gem.StormcallerArrow", 0x00093Eu, 1 },
        { "sup.Poison1", 0x00093Fu, 1 },
        { "gem.HeraldOfPlague", 0x000940u, 1 },
        { "sup.EnduringImpact1", 0x000941u, 1 },
        { "sup.EnduringImpact2", 0x000942u, 1 },
        { "gem.CombatFrenzy", 0x000943u, 1 },
        { "gem.ChargeRegulation", 0x000944u, 1 }
    }};

    // 독립 기대표에서 한 젬의 시작 지급 수(없으면 0)
    [[nodiscard]] constexpr std::int32_t ExpectedGen1StarterCount(std::string_view contentId) noexcept
    {
        for (const auto& item : kGen1StarterExpectations) {
            if (item.contentId == contentId) {
                return item.count;
            }
        }
        return 0;
    }

    struct StarterExpectationCheckResult
    {
        bool ok = false;
        std::string detail;
    };

    // P4b 계획 4.11: 독립 기대표(kGen1StarterExpectations)와 생산 표(ReadyStarterContent(1))가 같은지 대조한다.
    // 묶음마다 ready가 늘었는데 기대표를 고치지 않으면 단위 시험에서 즉시 실패한다.
    [[nodiscard]] inline StarterExpectationCheckResult VerifyGen1StarterExpectationsMatch(
        std::span<const Gen1StarterExpectation> expectations,
        std::span<const GemForms::StarterContentItem> readyItems)
    {
        std::vector<GemForms::StarterContentItem> expectedItems;
        expectedItems.reserve(expectations.size());
        for (const auto& exp : expectations) {
            if (exp.contentId.empty() || exp.localFormId == 0 || exp.count != 1) {
                return {
                    false,
                    std::format("Invalid starter expectation entry: id='{}', form=0x{:X}, count={}",
                        exp.contentId, exp.localFormId, exp.count)
                };
            }
            expectedItems.push_back(GemForms::StarterContentItem{ exp.contentId, exp.localFormId });
        }

        std::vector<GemForms::StarterContentItem> actualItems(readyItems.begin(), readyItems.end());
        auto byId = [](const GemForms::StarterContentItem& a, const GemForms::StarterContentItem& b) {
            if (a.contentId != b.contentId) {
                return a.contentId < b.contentId;
            }
            return a.localFormId < b.localFormId;
        };
        std::ranges::sort(expectedItems, byId);
        std::ranges::sort(actualItems, byId);

        for (std::size_t i = 1; i < expectedItems.size(); ++i) {
            if (expectedItems[i].contentId == expectedItems[i - 1].contentId) {
                return { false, std::format("Duplicate contentId in expectations: {}", expectedItems[i].contentId) };
            }
        }
        for (std::size_t i = 1; i < actualItems.size(); ++i) {
            if (actualItems[i].contentId == actualItems[i - 1].contentId) {
                return { false, std::format("Duplicate contentId in ready starter items: {}", actualItems[i].contentId) };
            }
        }

        if (expectedItems.size() != actualItems.size()) {
            return {
                false,
                std::format("Gen1 starter count mismatch: expectations={}, readyStarterContent={}",
                    expectedItems.size(), actualItems.size())
            };
        }
        for (std::size_t i = 0; i < expectedItems.size(); ++i) {
            if (expectedItems[i] != actualItems[i]) {
                return {
                    false,
                    std::format("Gen1 starter mismatch at [{}]: expected=({}, 0x{:X}), actual=({}, 0x{:X})",
                        i,
                        expectedItems[i].contentId, expectedItems[i].localFormId,
                        actualItems[i].contentId, actualItems[i].localFormId)
                };
            }
        }
        return { true, "ok" };
    }

    struct CleanupItemExpectationInput
    {
        std::size_t plannedSlottedSpark = 0;
        std::size_t plannedOldChain = 0;
        bool giveStarterGems = true;
        std::int32_t sparkPre = 0;
        std::int32_t sparkActual = 0;
        std::size_t sparkLost = 0;
        std::int32_t oldChainPre = 0;
        std::int32_t oldChainActual = 0;
        std::size_t oldChainLost = 0;
        std::int32_t newChainPre = 0;
        std::int32_t newChainActual = 0;
        std::size_t newChainLost = 0;
        GemForms::StarterGrantReport starterReport;
    };

    struct CleanupItemExpectationResult
    {
        bool ok = false;
        bool inputRequirementMet = false;
        std::int32_t expectedSparkDelta = 0;
        std::int32_t expectedOldChainDelta = 0;
        std::int32_t expectedNewChainDelta = 0;
        std::int32_t expectedStarterSparkDelta = 0;
        std::int32_t actualStarterSparkDelta = 0;
        bool sparkCountOk = false;
        bool oldChainCountOk = false;
        bool newChainCountOk = false;
        bool zeroLossOk = false;
        bool starterGrantOk = false;
        std::string summary;
    };

    [[nodiscard]] inline std::vector<std::string> ExpectedGen1StarterIdsForConfig(bool giveStarterGems)
    {
        std::vector<std::string> ids;
        if (!giveStarterGems) {
            return ids;
        }
        ids.reserve(kGen1StarterExpectations.size());
        for (const auto& item : kGen1StarterExpectations) {
            ids.emplace_back(item.contentId);
        }
        return ids;
    }

    // F6: cleanup C3 독립 기대값 판정(제품 returnedByForm에 의존하지 않고 입력 계획·설정·손실·시작 지급 ID별 증분을 따로 검증).
    [[nodiscard]] inline CleanupItemExpectationResult EvaluateCleanupItemExpectation(
        const CleanupItemExpectationInput& in)
    {
        CleanupItemExpectationResult out;
        // 소켓 구판 Spark 수 N은 입력마다 다르다(지금 시험 세이브는 0). Spark(0x880)는 구판 반환 N + 시작 지급 몫.
        out.inputRequirementMet = (in.plannedOldChain >= 1);
        out.expectedStarterSparkDelta = in.giveStarterGems ? 1 : 0;
        out.expectedSparkDelta = static_cast<std::int32_t>(in.plannedSlottedSpark) + out.expectedStarterSparkDelta;
        out.expectedOldChainDelta = static_cast<std::int32_t>(in.plannedOldChain);
        // 구판 Chain(0x882) 반환은 신판 Chain I(0x8D2)로 바뀌지 않는다. 신판 Chain I의 증분은 독립 기대표의 시작 지급 몫뿐이다
        // (P4b-2에서 sup.Chain1이 ready가 되어 시작 지급에 들어감, 그 전에는 +0).
        out.expectedNewChainDelta = in.giveStarterGems ? ExpectedGen1StarterCount("sup.Chain1") : 0;

        out.sparkCountOk = (in.sparkActual == in.sparkPre + out.expectedSparkDelta);
        out.oldChainCountOk = (in.oldChainActual == in.oldChainPre + out.expectedOldChainDelta);
        out.newChainCountOk = (in.newChainActual == in.newChainPre + out.expectedNewChainDelta);
        out.zeroLossOk = (in.sparkLost == 0 && in.oldChainLost == 0 && in.newChainLost == 0);

        // 시작 지급 보고는 독립 기대표의 젬마다 정확히 한 항목이어야 하고(Spark는 위 수량 판정에도 들어감),
        // 기대표 밖 항목은 실패다. 켜져 있으면 모두 지급(+1), 꺼져 있으면 모두 설정으로 꺼짐(0).
        std::array<std::size_t, kGen1StarterExpectations.size()> seen{};
        bool otherEntriesOk = true;
        for (const auto& entry : in.starterReport.entries) {
            const auto it = std::ranges::find(kGen1StarterExpectations, std::string_view(entry.contentId),
                &Gen1StarterExpectation::contentId);
            if (it == kGen1StarterExpectations.end()) {
                otherEntriesOk = false;
                continue;
            }
            ++seen[static_cast<std::size_t>(it - kGen1StarterExpectations.begin())];
            if (entry.contentId == "gem.Spark") {
                out.actualStarterSparkDelta += entry.countDelta;
            }
            if (in.giveStarterGems) {
                otherEntriesOk &= (entry.status == GemForms::StarterGrantStatus::Granted && entry.countDelta == it->count);
            } else {
                otherEntriesOk &= (entry.status == GemForms::StarterGrantStatus::DisabledByConfig && entry.countDelta == 0);
            }
        }
        const bool eachOnce = std::ranges::all_of(seen, [](std::size_t n) { return n == 1; });
        const auto expectedEntries = kGen1StarterExpectations.size();
        const bool reportCountsOk = in.giveStarterGems
            ? (in.starterReport.GrantedCount() == expectedEntries && in.starterReport.FailedCount() == 0 &&
                  in.starterReport.DisabledCount() == 0)
            : (in.starterReport.GrantedCount() == 0 && in.starterReport.FailedCount() == 0 &&
                  in.starterReport.DisabledCount() == expectedEntries);
        out.starterGrantOk = eachOnce &&
            (out.actualStarterSparkDelta == out.expectedStarterSparkDelta) &&
            otherEntriesOk && reportCountsOk;

        out.ok = out.inputRequirementMet && out.sparkCountOk && out.oldChainCountOk &&
            out.newChainCountOk && out.zeroLossOk && out.starterGrantOk;

        out.summary = std::format(
            "GiveStarterGems={}, Spark(0x880)[pre={}, indepExp={} (+{}), actual={}, lost={}], "
            "oldChain(0x882)[pre={}, planned={}, indepExp={} (+{}), actual={}, lost={}], "
            "newChainI(0x8D2)[pre={}, indepExp={} (+{} 시작 지급만), actual={}, lost={}], "
            "starterSparkDelta={}/{} (ok={})",
            in.giveStarterGems,
            in.sparkPre, in.sparkPre + out.expectedSparkDelta, out.expectedSparkDelta, in.sparkActual, in.sparkLost,
            in.oldChainPre, in.plannedOldChain, in.oldChainPre + out.expectedOldChainDelta, out.expectedOldChainDelta,
            in.oldChainActual, in.oldChainLost,
            in.newChainPre, in.newChainPre + out.expectedNewChainDelta, out.expectedNewChainDelta, in.newChainActual, in.newChainLost,
            out.actualStarterSparkDelta, out.expectedStarterSparkDelta, out.starterGrantOk);
        return out;
    }
}
