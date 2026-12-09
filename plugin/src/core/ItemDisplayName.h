#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <string>
#include <string_view>

namespace SkyrimPoE::Core
{
    class Gen1ItemPack;
    struct Gen1ItemBase;
    struct Gen1ItemRecord;
    struct Gen1RareNameWord;
    enum class GemKind : std::uint8_t;

    inline constexpr std::size_t kMaxGen1NameBytes = 256;

    bool IsValidUtf8DisplayName(std::string_view text);
    std::string TruncateUtf8Bytes(std::string_view text, std::size_t maxBytes);
    std::string ExtractCustomBaseName(std::string_view displayName, bool isPlayerSet, std::uint16_t customNameLength);

    struct CalamityMarkerSlices
    {
        std::string leading;
        std::string core;
        std::string trailing;
    };

    CalamityMarkerSlices SplitCalamityMarkers(std::string_view name);
    std::string ReattachCalamityMarkers(const CalamityMarkerSlices& slices, std::string_view newCore);
    std::string FitDisplayNameCore(const CalamityMarkerSlices& slices, std::string_view core);
    // The base form's name without Calamity-style markers, as a view into it. Names we compose start from this core,
    // so a marked base name ("검★", "* 성검") leaves no marker that a later ownership check would split off our own
    // name and so lose it.
    std::string_view BaseNameCore(std::string_view baseFormName);
    // Skyrim keeps display names in its case-insensitive string pool, which can hand back an earlier spelling that
    // differs only in ASCII case, so display names compare with ASCII case folded the same way.
    bool SameDisplayName(std::string_view lhs, std::string_view rhs);

    // The weight of the first non-default tag the base has, in the word's source order (zero excludes the word).
    // Nothing when no such tag matches; RollGen1RareName then falls back to the default weights.
    std::optional<std::uint32_t> Gen1RareWordTagWeight(const Gen1RareNameWord& word, const Gen1ItemBase& base);
    // A name stream seeded from a copy of the shared generator, mixed so it never repeats that generator's next output.
    std::mt19937_64 Gen1RareNameRng(std::mt19937_64 source);
    std::string RollGen1RareName(const Gen1ItemPack& pack, const Gen1ItemBase& base, std::mt19937_64& rng);
    std::string Gen1EquipmentDisplayName(const Gen1ItemPack& pack, const Gen1ItemRecord& item,
        std::string_view baseFormName);
    std::string Gen1GemDisplayName(std::string_view baseFormName, std::uint32_t generation,
        GemKind kind, std::uint8_t level, bool recovering, bool retired);

    struct NameOwnershipInput
    {
        bool hasShadowingOriginalRefName = false;
        bool hasDisplayNameText = false;
        bool hasOwnerQuest = false;
        bool isPlayerSet = false;
        std::string_view displayName;
        std::uint16_t customNameLength = 0;
        std::string_view baseFormName;
        std::string_view appliedName;
    };

    bool CanOverwriteName(const NameOwnershipInput& in);
    bool CanStripNameForUninstall(const NameOwnershipInput& in);
    // True when a name we applied was visibly replaced by someone else, so the ledger should forget it.
    // A shadowing original reference hides the local text without proving it changed, so it keeps ownership.
    bool ShouldReleaseNameOwnership(const NameOwnershipInput& in);

    std::optional<std::string> ShouldCopyCustomNameOnSplit(bool isPlayerSet, bool hasDisplayNameText, bool hasOwnerQuest,
        std::string_view displayName, std::uint16_t customNameLength);
}
