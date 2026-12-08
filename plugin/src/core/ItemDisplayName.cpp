#include "ItemDisplayName.h"

#include <algorithm>

namespace SkyrimPoE::Core
{
    namespace
    {
        bool IsContinuation(unsigned char byte)
        {
            return (byte & 0xC0) == 0x80;
        }

        std::size_t Utf8CharacterBytes(std::string_view remaining)
        {
            const auto first = static_cast<unsigned char>(remaining.front());
            if (first < 0x80) return 1;
            if (first < 0xC2 || first > 0xF4) return 0;
            const std::size_t width = first < 0xE0 ? 2 : first < 0xF0 ? 3 : 4;
            if (remaining.size() < width || !std::ranges::all_of(remaining.substr(1, width - 1), IsContinuation)) return 0;
            const auto second = static_cast<unsigned char>(remaining[1]);
            // Reject overlong sequences, surrogate code points, and values above U+10FFFF.
            if ((first == 0xE0 && second < 0xA0) || (first == 0xED && second >= 0xA0) ||
                (first == 0xF0 && second < 0x90) || (first == 0xF4 && second >= 0x90)) return 0;
            return width;
        }

        constexpr std::string_view kStar = "\xE2\x98\x85";

        std::size_t LeadingMarkerBytes(std::string_view text)
        {
            const auto start = text.find_first_not_of(' ');
            if (start == text.npos) return 0;
            auto remaining = text.substr(start);
            if (remaining.starts_with(kStar)) {
                while (remaining.starts_with(kStar)) remaining.remove_prefix(kStar.size());
            } else {
                const auto stars = remaining.find_first_not_of('*');
                if (stars == 0 || stars > 3 || remaining[stars] != ' ') return 0;
                remaining.remove_prefix(stars);
            }
            const auto endSpaces = remaining.find_first_not_of(' ');
            return endSpaces == remaining.npos ? text.size() : text.size() - remaining.size() + endSpaces;
        }

        std::size_t TrailingMarkerStart(std::string_view text)
        {
            const auto last = text.find_last_not_of(' ');
            if (last == text.npos) return text.size();
            auto remaining = text.substr(0, last + 1);
            const auto marker = remaining.ends_with(kStar) ? kStar : std::string_view("*");
            unsigned count = 0;
            while (remaining.ends_with(marker)) {
                remaining.remove_suffix(marker.size());
                if (++count > 3) return text.size();
            }
            if (!count) return text.size();
            const auto coreEnd = remaining.find_last_not_of(' ');
            return coreEnd == remaining.npos ? 0 : coreEnd + 1;
        }

        bool IsProtectedName(const NameOwnershipInput& in)
        {
            return in.hasShadowingOriginalRefName || in.hasDisplayNameText || in.hasOwnerQuest;
        }

        std::string NameCore(const NameOwnershipInput& in)
        {
            return SplitCalamityMarkers(ExtractCustomBaseName(in.displayName, in.isPlayerSet, in.customNameLength)).core;
        }
    }

    bool IsValidUtf8DisplayName(std::string_view text)
    {
        while (!text.empty()) {
            const auto first = static_cast<unsigned char>(text.front());
            const auto width = Utf8CharacterBytes(text);
            if (!width || first < 0x20 || first == 0x7F) return false;
            text.remove_prefix(width);
        }
        return true;
    }

    std::string TruncateUtf8Bytes(std::string_view text, std::size_t maxBytes)
    {
        auto remaining = text.substr(0, std::min(maxBytes, text.size()));
        const auto limit = remaining.size();
        while (!remaining.empty()) {
            const auto width = Utf8CharacterBytes(remaining);
            if (!width) break;
            remaining.remove_prefix(width);
        }
        return std::string(text.substr(0, limit - remaining.size()));
    }

    std::string ExtractCustomBaseName(std::string_view displayName, bool isPlayerSet, std::uint16_t customNameLength)
    {
        if (!isPlayerSet) return {};
        if (customNameLength == 0 || customNameLength >= displayName.size()) {
            return std::string(displayName);
        }
        return IsValidUtf8DisplayName(displayName)
            ? TruncateUtf8Bytes(displayName, customNameLength)
            : std::string(displayName.substr(0, customNameLength));
    }

    CalamityMarkerSlices SplitCalamityMarkers(std::string_view name)
    {
        auto core = name;
        for (unsigned pass = 0; pass < 4; ++pass) {
            const auto before = core.size();
            core.remove_prefix(LeadingMarkerBytes(core));
            core.remove_suffix(core.size() - TrailingMarkerStart(core));
            if (before == core.size()) break;
        }
        const auto leadingBytes = name.empty() ? 0 : static_cast<std::size_t>(core.data() - name.data());
        return { std::string(name.substr(0, leadingBytes)), std::string(core),
            std::string(name.substr(leadingBytes + core.size())) };
    }

    std::string ReattachCalamityMarkers(const CalamityMarkerSlices& slices, std::string_view newCore)
    {
        std::string name = slices.leading;
        name.append(newCore);
        name.append(slices.trailing);
        return name;
    }

    bool CanOverwriteName(const NameOwnershipInput& in)
    {
        if (IsProtectedName(in)) return false;
        if (!in.isPlayerSet) return true;
        if (!IsValidUtf8DisplayName(in.displayName)) return false;
        const auto core = NameCore(in);
        return (!in.baseFormName.empty() && core == in.baseFormName) ||
            (!in.appliedName.empty() && core == in.appliedName);
    }

    bool CanStripNameForUninstall(const NameOwnershipInput& in)
    {
        return !IsProtectedName(in) && in.isPlayerSet && IsValidUtf8DisplayName(in.displayName) &&
            !in.appliedName.empty() && NameCore(in) == in.appliedName;
    }

    std::optional<std::string> ShouldCopyCustomNameOnSplit(bool isPlayerSet, bool hasDisplayNameText, bool hasOwnerQuest,
        std::string_view displayName, std::uint16_t customNameLength)
    {
        if (hasDisplayNameText || hasOwnerQuest || !isPlayerSet) return std::nullopt;
        auto base = ExtractCustomBaseName(displayName, isPlayerSet, customNameLength);
        if (base.empty()) return std::nullopt;
        return base;
    }
}
