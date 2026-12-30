#pragma once

#include "runtime/GemFormTables.generated.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace SkyrimPoE::Core::GemForms
{
    // Only the isolated 1.0 ESP supplies these MISC records. Enumerate through the
    // loaded pack (engraving) or an actual form lookup (inventory).
    // 0x00094A는 젬이 아니라 전역 변수 SPOE_RainMotion이다.
    inline constexpr std::array kDevelopmentKeys{
        ContentGemKey{ "gem.RainOfArrows", 0x000948, true, GemExecution::S7 },
        ContentGemKey{ "gem.HailstormRounds", 0x000949, true, GemExecution::S7 },
        ContentGemKey{ "gem.SiphonElements", 0x00094B, true, GemExecution::S8 },
        ContentGemKey{ "gem.Snap", 0x00094C, true, GemExecution::S3 },
        ContentGemKey{ "gem.WarBanner", 0x00094D, true, GemExecution::S8 },
        ContentGemKey{ "gem.SnipersMark", 0x00094E, true, GemExecution::S13 },
        ContentGemKey{ "gem.SoulOffering", 0x00094F, true, GemExecution::S13 },
        ContentGemKey{ "gem.FragmentationRounds", 0x000950, true, GemExecution::S7 },
        // 0x951 and 0x952 belong to the placement power and turret.
        ContentGemKey{ "gem.FreezingMark", 0x000953, true, GemExecution::S13 },
        ContentGemKey{ "gem.Snipe", 0x000954, true, GemExecution::S7 },
        ContentGemKey{ "gem.Engage", 0x000955, true, GemExecution::S4 },
        ContentGemKey{ "gem.Eviscerate", 0x000956, true, GemExecution::S5 },
        ContentGemKey{ "gem.Sandblast", 0x000957, true, GemExecution::S13 },
        ContentGemKey{ "gem.FrostBomb", 0x000958, true, GemExecution::S3 },
        ContentGemKey{ "gem.ElementalWeakness", 0x000959, true, GemExecution::S3 },
        ContentGemKey{ "gem.WindDancer", 0x00095A, true, GemExecution::S8 },
        ContentGemKey{ "gem.GhostDance", 0x00095B, true, GemExecution::S8 },
        ContentGemKey{ "gem.InfernalCry", 0x00095C, true, GemExecution::S13 },
        ContentGemKey{ "gem.WhispersOfTheDamned", 0x00095D, true, GemExecution::S13 },
        ContentGemKey{ "sup.MagnifiedArea2", 0x00095E, true, GemExecution::S11 },
        ContentGemKey{ "sup.ProlongedDuration2", 0x00095F, true, GemExecution::S11 },
        ContentGemKey{ "sup.CooldownRecovery2", 0x000960, true, GemExecution::S11 },
        ContentGemKey{ "sup.RapidAttacks2", 0x000961, true, GemExecution::S11 },
        ContentGemKey{ "sup.ElementalArmament2", 0x000962, true, GemExecution::S11 },
        ContentGemKey{ "sup.CloseCombat2", 0x000963, true, GemExecution::S11 },
        // The 1.0 build expansion uses a contiguous range below sound records (0xA00).
        ContentGemKey{ "gem.Shroud", 0x000964, true, GemExecution::S13 },
        ContentGemKey{ "gem.Despair", 0x000965, true, GemExecution::S3 },
        ContentGemKey{ "gem.HeraldOfBlood", 0x000966, true, GemExecution::S9 },
        ContentGemKey{ "gem.RendingDash", 0x000967, true, GemExecution::S13 },
        ContentGemKey{ "gem.Eclipse", 0x000968, true, GemExecution::S13 },
        ContentGemKey{ "gem.ShockAndAwe", 0x000969, true, GemExecution::S13 },
        ContentGemKey{ "gem.WhirlingBlades", 0x00096A, true, GemExecution::S13 },
        ContentGemKey{ "gem.LeapSlam", 0x00096B, true, GemExecution::S13 },
        ContentGemKey{ "gem.RavenousSwarm", 0x00096C, true, GemExecution::S8 },
        ContentGemKey{ "gem.GasArrow", 0x00096D, true, GemExecution::S7 },
        ContentGemKey{ "gem.Intimidate", 0x00096E, true, GemExecution::S13 },
        ContentGemKey{ "gem.Barrage", 0x00096F, true, GemExecution::S13 },
        ContentGemKey{ "gem.Sunder", 0x000970, true, GemExecution::S13 },
        ContentGemKey{ "gem.AncestralCry", 0x000971, true, GemExecution::S13 },
        ContentGemKey{ "gem.SlicingWinds", 0x000972, true, GemExecution::S13 },
        ContentGemKey{ "gem.Tornado", 0x000973, true, GemExecution::S3 },
        ContentGemKey{ "gem.BladeOfNight", 0x000974, true, GemExecution::S13 },
        ContentGemKey{ "gem.Comet", 0x000975, true, GemExecution::S3 },
        ContentGemKey{ "gem.OilGrenade", 0x000976, true, GemExecution::S7 },
        ContentGemKey{ "gem.PainOffering", 0x000977, true, GemExecution::S13 },
        ContentGemKey{ "gem.Contagion", 0x000978, true, GemExecution::S3 },
        ContentGemKey{ "gem.Earthshatter", 0x000979, true, GemExecution::S13 },
        ContentGemKey{ "gem.ShadowAssault", 0x00097A, true, GemExecution::S13 },
        ContentGemKey{ "gem.EtherealKnives", 0x00097B, true, GemExecution::S13 },
        ContentGemKey{ "gem.IncendiaryShot", 0x00097C, true, GemExecution::S7 },
        ContentGemKey{ "gem.ResonatingShield", 0x00097D, true, GemExecution::S13 },
        ContentGemKey{ "gem.Entangle", 0x00097E, true, GemExecution::S3 },
        ContentGemKey{ "gem.Pounce", 0x00097F, true, GemExecution::S13 },
        ContentGemKey{ "gem.OrbOfStorms", 0x000980, true, GemExecution::S3 },
        ContentGemKey{ "gem.FrostWall", 0x000981, true, GemExecution::S3 },
        ContentGemKey{ "gem.GladiatorsProwess", 0x000982, true, GemExecution::S13 },
        ContentGemKey{ "gem.IceTippedArrows", 0x000983, true, GemExecution::S13 },
        ContentGemKey{ "gem.EchoingStrikes", 0x000984, true, GemExecution::S13 },
        ContentGemKey{ "gem.Thunderstorm", 0x000985, true, GemExecution::S3 },
        ContentGemKey{ "gem.BladeConduit", 0x000986, true, GemExecution::S13 },
        ContentGemKey{ "gem.SkeletalStormMage", 0x000987, true, GemExecution::S8 },
        ContentGemKey{ "gem.LivingBomb", 0x000988, true, GemExecution::S3 },
        ContentGemKey{ "gem.BladeVortex", 0x000989, true, GemExecution::S13 },
        ContentGemKey{ "gem.Earthrend", 0x00098A, true, GemExecution::S13 },
        ContentGemKey{ "gem.Firestorm", 0x00098B, true, GemExecution::S3 },
        ContentGemKey{ "gem.ForgeHammer", 0x00098C, true, GemExecution::S13 },
        ContentGemKey{ "gem.TornadoShot", 0x00098D, true, GemExecution::S7 },
        ContentGemKey{ "gem.BloodiedBlade", 0x00098E, true, GemExecution::S13 },
        ContentGemKey{ "gem.ArmourBreaker", 0x00098F, true, GemExecution::S13 },
        ContentGemKey{ "gem.ManaTempest", 0x000990, true, GemExecution::S3 },
        ContentGemKey{ "gem.Berserk", 0x000991, true, GemExecution::S8 },
        ContentGemKey{ "gem.Blasphemy", 0x000992, true, GemExecution::S10 },
        ContentGemKey{ "gem.ManaRemnants", 0x000993, true, GemExecution::S8 },
        ContentGemKey{ "gem.ScavengedPlating", 0x000994, true, GemExecution::S8 },
        ContentGemKey{ "gem.WitheringPresence", 0x000995, true, GemExecution::S8 },
        ContentGemKey{ "gem.OverwhelmingPresence", 0x000996, true, GemExecution::S8 },
        ContentGemKey{ "gem.EternalRage", 0x000997, true, GemExecution::S8 },
        ContentGemKey{ "gem.Convalescence", 0x000998, true, GemExecution::S8 },
        ContentGemKey{ "gem.DefianceBanner", 0x000999, true, GemExecution::S8 },
        ContentGemKey{ "gem.ProjectedMirage", 0x00099A, true, GemExecution::S10 },
        ContentGemKey{ "gem.DreadBanner", 0x00099B, true, GemExecution::S8 },
        ContentGemKey{ "gem.MagmaBarrier", 0x00099C, true, GemExecution::S8 },
        ContentGemKey{ "gem.ElementalConflux", 0x00099D, true, GemExecution::S8 },
        ContentGemKey{ "gem.GrimBargain", 0x00099E, true, GemExecution::S8 },
        ContentGemKey{ "sup.Efficiency2", 0x00099F, true, GemExecution::S11 },
        ContentGemKey{ "sup.Rage3", 0x0009A0, true, GemExecution::S11 },
        ContentGemKey{ "sup.HarmonicRemnants2", 0x0009A1, true, GemExecution::S11 },
        ContentGemKey{ "sup.AbundantRemnants2", 0x0009A2, true, GemExecution::S11 },
        ContentGemKey{ "sup.AncestralCall2", 0x0009A3, true, GemExecution::S11 },
    };
    inline constexpr auto kDevelopmentForms = [] {
        std::array<GemForm, kDevelopmentKeys.size()> forms{};
        std::ranges::transform(kDevelopmentKeys, forms.begin(), [](const ContentGemKey& key) {
            return GemForm{ key.localFormId, GemFormStatus::Staged, "", key.contentId };
        });
        return forms;
    }();
    constexpr bool DevelopmentOnly(std::string_view id)
    {
        return std::ranges::contains(kDevelopmentKeys, id, &ContentGemKey::contentId);
    }
    [[nodiscard]] constexpr bool HoldsSkillGem(std::string_view id) noexcept
    {
        return id == "gem.Blasphemy" || id == "gem.ProjectedMirage" || id == "gem.Pounce";
    }

    template<class T, std::size_t N, std::size_t M>
    constexpr auto Joined(const std::array<T, N>& first, const std::array<T, M>& second)
    {
        std::array<T, N + M> result{};
        std::ranges::copy(second, std::ranges::copy(first, result.begin()).out);
        return result;
    }
    inline constexpr auto kKnownContent = Joined(kContentKeys, kDevelopmentKeys);
    inline constexpr auto kKnownPhysical = Joined(kPhysicalForms, kDevelopmentForms);

    // The save reader also calls this rule before a data pack is available. All S7
    // entries in this build have MirageArcherCanUse on the shot or the ammo effect.
    [[nodiscard]] constexpr bool AllowedMetaSkill(std::string_view parent, std::string_view child) noexcept
    {
        if (parent == "gem.Pounce") return child == "gem.FreezingMark" || child == "gem.SnipersMark";
        if (parent == "gem.Blasphemy") return child == "gem.Despair" || child == "gem.ElementalWeakness";
        if (parent != "gem.ProjectedMirage") return false;
        const auto item = std::ranges::find(kKnownContent, child, &ContentGemKey::contentId);
        return item != kKnownContent.end() && item->ready && item->execution == GemExecution::S7;
    }

    inline constexpr std::size_t kStage5GemStartIndex = 9;
    inline constexpr std::size_t kMaxStarterGrantedRecordIds = 256;
    inline constexpr std::uint8_t kGen1StarterSockets = 2;
    inline constexpr std::uint8_t kMaxGemSocketLimit = 5;

    // 결정 270: 세대 1 새 젬은 보조 소켓 2칸(P5 쥬얼러 오브로 5칸까지), 세대 0은 INI StarterSockets 유지.
    [[nodiscard]] constexpr std::uint8_t DefaultStarterSockets(
        std::uint32_t generation, std::uint8_t legacyStarterSockets = 3) noexcept
    {
        if (generation == 0) {
            return legacyStarterSockets > kMaxGemSocketLimit ? kMaxGemSocketLimit : legacyStarterSockets;
        }
        return kGen1StarterSockets;
    }

    struct StarterContentItem
    {
        std::string_view contentId;
        std::uint32_t localFormId = 0;

        bool operator==(const StarterContentItem&) const = default;
    };

    enum class StarterGrantStatus : std::uint8_t
    {
        Granted = 0,
        Failed = 1,
        DisabledByConfig = 2
    };

    struct StarterGrantEntry
    {
        std::string contentId;
        std::uint32_t localFormId = 0;
        StarterGrantStatus status = StarterGrantStatus::Failed;
        std::int32_t countDelta = 0;

        bool operator==(const StarterGrantEntry&) const = default;
    };

    struct StarterGrantReport
    {
        std::uint32_t generation = 0;
        bool configEnabled = true;
        std::vector<StarterGrantEntry> entries;

        [[nodiscard]] std::size_t CountByStatus(StarterGrantStatus status) const noexcept
        {
            return static_cast<std::size_t>(std::ranges::count(entries, status, &StarterGrantEntry::status));
        }

        [[nodiscard]] std::size_t GrantedCount() const noexcept { return CountByStatus(StarterGrantStatus::Granted); }
        [[nodiscard]] std::size_t FailedCount() const noexcept { return CountByStatus(StarterGrantStatus::Failed); }
        [[nodiscard]] std::size_t DisabledCount() const noexcept { return CountByStatus(StarterGrantStatus::DisabledByConfig); }

        bool operator==(const StarterGrantReport&) const = default;
    };

    [[nodiscard]] constexpr const GemForm* FindPhysical(std::uint32_t localId) noexcept
    {
        const auto it = std::ranges::find(kKnownPhysical, localId, &GemForm::localFormId);
        return it == kKnownPhysical.end() ? nullptr : &*it;
    }

    [[nodiscard]] constexpr const LegacyGemKey* FindLegacy(std::string_view gemId) noexcept
    {
        const auto it = std::ranges::find(kLegacyKeys, gemId, &LegacyGemKey::gemId);
        return it == kLegacyKeys.end() ? nullptr : &*it;
    }

    [[nodiscard]] constexpr const ContentGemKey* FindContent(std::string_view contentId) noexcept
    {
        const auto it = std::ranges::find(kKnownContent, contentId, &ContentGemKey::contentId);
        return it == kKnownContent.end() ? nullptr : &*it;
    }

    [[nodiscard]] constexpr std::span<const LegacyGemKey> StarterForms(
        std::uint32_t generation, bool stage5Only = false) noexcept
    {
        if (generation != 0) return {};
        const std::span<const LegacyGemKey> forms = kLegacyKeys;
        return stage5Only ? forms.subspan(kStage5GemStartIndex) : forms;
    }

    // 7단계 G1(결정 240): 세대 1 시작 물건 = kContentKeys 중 ready인 항목(contentId, localFormId).
    [[nodiscard]] inline std::span<const StarterContentItem> ReadyStarterContent(std::uint32_t generation = 1) noexcept
    {
        static constexpr auto ready = [] {
            constexpr auto count = std::ranges::count(kContentKeys, true, &ContentGemKey::ready);
            std::array<StarterContentItem, count> items{};
            auto out = items.begin();
            for (const auto& entry : kContentKeys) {
                if (entry.ready) {
                    *out++ = StarterContentItem{ entry.contentId, entry.localFormId };
                }
            }
            return items;
        }();
        return generation == 1 ? std::span<const StarterContentItem>(ready) : std::span<const StarterContentItem>{};
    }

    // 준비된 시작 대상과 이미 지급 기록(STRT)에 있는 ID 목록을 대조해 아직 안 받은 ready 항목만 순서를 유지해 돌려준다.
    [[nodiscard]] inline std::vector<StarterContentItem> PendingStarterContent(
        std::span<const StarterContentItem> readyItems,
        std::span<const std::string> grantedIds)
    {
        std::vector<StarterContentItem> pending;
        pending.reserve(readyItems.size());
        for (const auto& item : readyItems) {
            if (item.contentId.empty()) {
                continue;
            }
            const bool alreadyGranted = std::ranges::find(grantedIds, item.contentId) != grantedIds.end();
            const bool alreadyPending = std::ranges::find(pending, item.contentId, &StarterContentItem::contentId) != pending.end();
            if (!alreadyGranted && !alreadyPending) {
                pending.push_back(item);
            }
        }
        return pending;
    }

    // 순수 시작 지급 실행기: 실물 지급 콜백이 수량 증가(1 이상)를 돌려줄 때만 grantedIds에 기록한다.
    // 2 이상은 실물이 들어간 것이므로 기록한다(기록하지 않으면 로드마다 다시 준다). 0 이하·없음·예외는 실패.
    template <class GrantOne>
    [[nodiscard]] StarterGrantReport ApplyStarterGrant(
        std::uint32_t generation,
        std::span<const StarterContentItem> readyItems,
        bool giveStarterGemsConfig,
        std::vector<std::string>& grantedIds,
        GrantOne&& grantOne)
    {
        StarterGrantReport report{ .generation = generation, .configEnabled = giveStarterGemsConfig };
        const auto pending = PendingStarterContent(readyItems, grantedIds);
        report.entries.reserve(pending.size());
        if (!giveStarterGemsConfig) {
            for (const auto& item : pending) {
                report.entries.push_back(StarterGrantEntry{
                    std::string(item.contentId), item.localFormId, StarterGrantStatus::DisabledByConfig, 0
                });
            }
            return report;
        }
        for (const auto& item : pending) {
            if (grantedIds.size() >= kMaxStarterGrantedRecordIds) {
                report.entries.push_back(StarterGrantEntry{
                    std::string(item.contentId), item.localFormId, StarterGrantStatus::Failed, 0
                });
                continue;
            }
            std::optional<std::int32_t> delta;
            try {
                delta = grantOne(item);
            } catch (...) {
                delta = std::nullopt;
            }
            if (delta && *delta >= 1) {
                grantedIds.emplace_back(item.contentId);
                report.entries.push_back(StarterGrantEntry{
                    std::string(item.contentId), item.localFormId, StarterGrantStatus::Granted, *delta
                });
            } else {
                report.entries.push_back(StarterGrantEntry{
                    std::string(item.contentId), item.localFormId, StarterGrantStatus::Failed, delta.value_or(0)
                });
            }
        }
        return report;
    }

    [[nodiscard]] inline std::span<const std::string_view> DropIds(std::uint32_t generation) noexcept
    {
        static constexpr auto legacy = [] {
            std::array<std::string_view, kLegacyKeys.size() - kStage5GemStartIndex> ids{};
            std::ranges::transform(StarterForms(0, true), ids.begin(), &LegacyGemKey::gemId);
            return ids;
        }();
        static constexpr auto ready = [] {
            constexpr auto count = std::ranges::count(kContentKeys, true, &ContentGemKey::ready);
            std::array<std::string_view, count> ids{};
            auto out = ids.begin();
            for (const auto& entry : kContentKeys) {
                if (entry.ready) *out++ = entry.contentId;
            }
            return ids;
        }();
        if (generation == 0) return legacy;
        if (generation == 1) return ready;
        return {};
    }

    // Cleanup always interprets the source save's unprefixed keys.
    [[nodiscard]] constexpr std::uint32_t LegacyReturnForm(std::string_view gemId) noexcept
    {
        const auto* entry = FindLegacy(gemId);
        return entry ? entry->localFormId : 0;
    }

    [[nodiscard]] constexpr std::uint32_t ActiveForm(std::uint32_t generation, std::string_view gemId) noexcept
    {
        if (generation == 0) return LegacyReturnForm(gemId);
        const auto* entry = generation == 1 ? FindContent(gemId) : nullptr;
        return entry && entry->ready ? entry->localFormId : 0;
    }

    [[nodiscard]] constexpr bool IsRecoveryForm(std::uint32_t generation, const GemForm& form) noexcept
    {
        return (generation == 0 && !form.legacyId.empty()) || generation == 1;
    }

    [[nodiscard]] constexpr std::uint32_t RecoveryForm(std::uint32_t generation, std::string_view gemId) noexcept
    {
        if (generation == 1) {
            if (const auto* entry = FindContent(gemId)) return entry->localFormId;
        }
        return generation <= 1 ? LegacyReturnForm(gemId) : 0;
    }

    template <class Observe>
    void ObservePhysicalForms(Observe&& observe)
    {
        for (const auto& form : kPhysicalForms) {
            observe(form);
        }
    }

    [[nodiscard]] constexpr std::string_view InventoryId(std::uint32_t generation, const GemForm& form) noexcept
    {
        if (generation == 0) return form.legacyId;
        return generation == 1 && !form.contentId.empty() ? form.contentId : form.legacyId;
    }

    enum class GemUseReason { Unknown, Available, Legacy, NotReady };

    struct GemUse
    {
        bool recognized = false;
        GemUseReason reason = GemUseReason::Unknown;
        bool equip = false;
        bool socket = false;
        bool execute = false;
    };

    template <class ReadyPred>
    [[nodiscard]] constexpr GemUse ClassifyUseWithReady(
        std::uint32_t generation, std::string_view gemId, ReadyPred&& isReady)
    {
        if (generation == 0 && FindLegacy(gemId)) {
            const bool support = gemId.starts_with("Support") && gemId != "SupportCastOnCriticalStrike";
            return { true, GemUseReason::Available, !support, true, !support };
        }
        if (generation == 1) {
            if (const auto* entry = FindContent(gemId)) {
                const bool ready = isReady(entry->contentId, entry->ready);
                const bool active = entry->execution != GemExecution::S11;
                return { true, ready ? GemUseReason::Available : GemUseReason::NotReady,
                    active && ready, ready, active && ready };
            }
            if (FindLegacy(gemId)) return { true, GemUseReason::Legacy };
        }
        return {};
    }

    [[nodiscard]] constexpr GemUse ClassifyUse(std::uint32_t generation, std::string_view gemId) noexcept
    {
        return ClassifyUseWithReady(
            generation,
            gemId,
            [](std::string_view, bool tableReady) noexcept { return tableReady; });
    }

    [[nodiscard]] constexpr std::string_view UseReasonText(GemUseReason reason) noexcept
    {
        switch (reason) {
        case GemUseReason::Available: return {};
        case GemUseReason::Legacy: return "구판 PoE1 젬입니다.";
        case GemUseReason::NotReady: return "PoE2 젬: 아직 구현 안 됨";
        case GemUseReason::Unknown: return "알 수 없는 젬입니다.";
        }
        return {};
    }

    // Generation-zero execution retains its exact ID dispatch. Generation one gates by readiness.
    [[nodiscard]] constexpr bool AllowsExecution(std::uint32_t generation, std::string_view gemId) noexcept
    {
        return generation == 0 || ClassifyUse(generation, gemId).execute;
    }
}
