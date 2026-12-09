#include "ItemDisplayName.h"

#include "Gen1ItemPack.h"
#include "Types.h"

#include <algorithm>
#include <array>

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

        std::string_view Localized(std::string_view ko, std::string_view en)
        {
            return ko.empty() ? en : ko;
        }

        std::string FormatName(const Gen1LocalizedName& format, const std::array<std::string_view, 3>& arguments)
        {
            const auto pattern = Localized(format.textKo, format.textEn);
            std::string result;
            for (std::size_t i = 0; i < pattern.size(); ++i) {
                if (pattern[i] == '{' && i + 2 < pattern.size() && pattern[i + 2] == '}' &&
                    pattern[i + 1] >= '0' && pattern[i + 1] <= '2') {
                    result.append(arguments[pattern[i + 1] - '0']);
                    i += 2;
                } else {
                    result.push_back(pattern[i]);
                }
            }
            return TruncateUtf8Bytes(result, kMaxGen1NameBytes);
        }

        std::string_view RollNameWord(const std::vector<Gen1RareNameWord>& words,
            const Gen1ItemBase& base, std::mt19937_64& rng)
        {
            std::vector<std::uint64_t> weights;
            weights.reserve(words.size());
            std::uint64_t total = 0;
            for (const auto& word : words) {
                const std::uint64_t weight = Gen1RareWordTagWeight(word, base).value_or(0);
                weights.push_back(weight);
                total += weight;
            }
            if (total == 0) {
                for (std::size_t i = 0; i < words.size(); ++i) {
                    weights[i] = words[i].WeightFor("default").value_or(0);
                    total += weights[i];
                }
            }
            if (total == 0) return {};
            auto draw = std::uniform_int_distribution<std::uint64_t>(0, total - 1)(rng);
            for (std::size_t i = 0; i < weights.size(); ++i) {
                if (draw < weights[i]) return Localized(words[i].text.textKo, words[i].text.textEn);
                draw -= weights[i];
            }
            return {};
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

    std::string FitDisplayNameCore(const CalamityMarkerSlices& slices, std::string_view core)
    {
        const auto markerBytes = slices.leading.size() + slices.trailing.size();
        return markerBytes < kMaxGen1NameBytes ? TruncateUtf8Bytes(core, kMaxGen1NameBytes - markerBytes) : std::string{};
    }

    std::string_view BaseNameCore(std::string_view baseFormName)
    {
        const auto slices = SplitCalamityMarkers(baseFormName);
        return baseFormName.substr(slices.leading.size(), slices.core.size());
    }

    bool SameDisplayName(std::string_view lhs, std::string_view rhs)
    {
        const auto fold = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        return lhs.size() == rhs.size() && std::ranges::equal(lhs, rhs, {}, fold, fold);
    }

    std::optional<std::uint32_t> Gen1RareWordTagWeight(const Gen1RareNameWord& word, const Gen1ItemBase& base)
    {
        for (const auto& [tag, weight] : word.spawnWeights) {
            if (tag != "default" && std::ranges::find(base.tags, tag) != base.tags.end()) return weight;
        }
        return std::nullopt;
    }

    std::mt19937_64 Gen1RareNameRng(std::mt19937_64 source)
    {
        // SplitMix64 finalizer over a salted draw: the copy's first output is the shared generator's next one.
        auto seed = source() ^ 0x5265'6E61'6D65'4E61ull;
        seed = (seed ^ (seed >> 30)) * 0xBF58'476D'1CE4'E5B9ull;
        seed = (seed ^ (seed >> 27)) * 0x94D0'49BB'1331'11EBull;
        return std::mt19937_64{ seed ^ (seed >> 31) };
    }

    std::string RollGen1RareName(const Gen1ItemPack& pack, const Gen1ItemBase& base, std::mt19937_64& rng)
    {
        const auto& names = pack.Names();
        const auto prefix = RollNameWord(names.rarePrefixes, base, rng);
        const auto suffix = RollNameWord(names.rareSuffixes, base, rng);
        if (prefix.empty() || suffix.empty()) return {};
        return FormatName(names.rareTwoWord, { prefix, suffix, {} });
    }

    std::string Gen1EquipmentDisplayName(const Gen1ItemPack& pack, const Gen1ItemRecord& item,
        std::string_view baseFormName)
    {
        if (baseFormName.empty() || !IsValidUtf8DisplayName(baseFormName)) return {};
        if (item.rarity == Gen1Rarity::Rare && !item.rareName.empty()) {
            return TruncateUtf8Bytes(item.rareName + " · " + std::string(baseFormName), kMaxGen1NameBytes);
        }
        if (item.rarity != Gen1Rarity::Magic) return {};
        std::string_view prefix;
        std::string_view suffix;
        for (const auto& rolled : item.affixes) {
            if (const auto* affix = pack.FindAffix(rolled.affixId)) {
                auto& name = rolled.type == Gen1AffixType::Prefix ? prefix : suffix;
                name = Localized(affix->nameKo, affix->nameEn);
            }
        }
        const auto& names = pack.Names();
        if (!prefix.empty() && !suffix.empty()) return FormatName(names.magicPrefixSuffix, { baseFormName, prefix, suffix });
        if (!prefix.empty()) return FormatName(names.magicPrefix, { baseFormName, prefix, {} });
        if (!suffix.empty()) return FormatName(names.magicSuffix, { baseFormName, suffix, {} });
        return {};
    }

    std::string Gen1GemDisplayName(std::string_view baseFormName, std::uint32_t generation,
        GemKind kind, std::uint8_t level, bool recovering, bool retired)
    {
        if (generation == 0 || recovering || retired || kind == GemKind::Support || kind == GemKind::Unknown ||
            level == 0 || baseFormName.empty() || !IsValidUtf8DisplayName(baseFormName)) return {};
        const auto suffix = " Lv." + std::to_string(level);
        return TruncateUtf8Bytes(baseFormName, kMaxGen1NameBytes - suffix.size()) + suffix;
    }

    bool CanOverwriteName(const NameOwnershipInput& in)
    {
        if (IsProtectedName(in)) return false;
        if (!in.isPlayerSet) return true;
        if (!IsValidUtf8DisplayName(in.displayName)) return false;
        const auto core = NameCore(in);
        return (!in.baseFormName.empty() && SameDisplayName(core, in.baseFormName)) ||
            (!in.appliedName.empty() && SameDisplayName(core, in.appliedName));
    }

    bool CanStripNameForUninstall(const NameOwnershipInput& in)
    {
        return !IsProtectedName(in) && in.isPlayerSet && IsValidUtf8DisplayName(in.displayName) &&
            !in.appliedName.empty() && SameDisplayName(NameCore(in), in.appliedName);
    }

    bool ShouldReleaseNameOwnership(const NameOwnershipInput& in)
    {
        return !in.appliedName.empty() && !in.hasShadowingOriginalRefName && !CanOverwriteName(in);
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
