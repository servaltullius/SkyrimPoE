#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace SkyrimPoE::Core
{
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

    std::optional<std::string> ShouldCopyCustomNameOnSplit(bool isPlayerSet, bool hasDisplayNameText, bool hasOwnerQuest,
        std::string_view displayName, std::uint16_t customNameLength);
}
