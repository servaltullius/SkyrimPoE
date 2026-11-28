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
    // P4b-1(결정 281): Archmage를 ready로 켜면서 추가.
    inline constexpr std::array<Gen1StarterExpectation, 2> kGen1StarterExpectations{{
        { "gem.Spark", 0x000880u, 1 },
        { "gem.Archmage", 0x0008CAu, 1 }
    }};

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
        out.expectedNewChainDelta = 0;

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
            "newChainI(0x8D2)[pre={}, indepExp={} (+0), actual={}, lost={}], "
            "starterSparkDelta={}/{} (ok={})",
            in.giveStarterGems,
            in.sparkPre, in.sparkPre + out.expectedSparkDelta, out.expectedSparkDelta, in.sparkActual, in.sparkLost,
            in.oldChainPre, in.plannedOldChain, in.oldChainPre + out.expectedOldChainDelta, out.expectedOldChainDelta,
            in.oldChainActual, in.oldChainLost,
            in.newChainPre, in.newChainPre, in.newChainActual, in.newChainLost,
            out.actualStarterSparkDelta, out.expectedStarterSparkDelta, out.starterGrantOk);
        return out;
    }
}
