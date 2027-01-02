#include "core/SaveRecordFormat.h"
#include "core/DataPack.h"
#include "core/GemForms.h"
#include "core/Migration.h"
#include "core/NativeBinding.h"
#include "core/SaveAffixList.h"
#include "core/SaveCapPolicy.h"
#include "core/StarterChoice.h"
#include "core/TreeVersion.h"
#include "core/ComboKey.h"
#include "core/PowerSkills.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <iterator>
#include <limits>
#include <unordered_set>

namespace SkyrimPoE::Core::SaveRecord
{
    namespace
    {
        // Existing TREE v2 starts the class field with a bounded string length.
        constexpr auto kTreeClassSelectionMarker = std::numeric_limits<std::uint32_t>::max();

        struct RecordBuffer
        {
            RawSaveRecord record;

            bool WriteRecordData(const void* data, std::uint32_t size)
            {
                if (size > kMaxSaveRecordBytes - record.bytes.size()) {
                    return false;
                }
                const auto* bytes = static_cast<const std::uint8_t*>(data);
                if (size != 0) {
                    record.bytes.insert(record.bytes.end(), bytes, bytes + size);
                }
                return true;
            }
        };

        // 재검수 R-3: 상한을 넘으면 플레이어 소지품 → 바닥 → 그 밖 순으로 남긴다(Core::SelectEntriesWithinSaveCap).
        template <class Entry>
        [[nodiscard]] std::vector<std::size_t> SelectForSave(const std::vector<Entry>& entries, std::size_t cap)
        {
            std::vector<Core::SaveCapCandidate> cands;
            cands.reserve(entries.size());
            for (const auto& e : entries) {
                cands.push_back(Core::SaveCapCandidate{ e.key.ownerFormId, e.isWorld });
            }
            return Core::SelectEntriesWithinSaveCap(cands, cap, kPlayerRefFormId);
        }

        bool WriteString(RecordBuffer* intfc, const std::string& str)
        {
            return Core::WriteSaveString(
                [intfc](const void* data, std::uint32_t size) { return intfc->WriteRecordData(data, size); }, str);
        }

        bool AllowsRain(const SaveGeneration& generation) noexcept
        {
            return generation.contentGeneration == 1 && generation.gameVersion == "1.0-dev";
        }

        bool ContainsRain(const GemInstance& gem, unsigned depth = 0)
        {
            if (GemForms::DevelopmentOnly(gem.gemId)) return true;
            return depth < kMaxGemDepth && std::ranges::any_of(gem.socketedGems,
                [depth](const auto& child) { return ContainsRain(child, depth + 1); });
        }

        bool ValidGemKey(std::uint32_t generation, std::string_view key, bool allowNativeKey = false) noexcept
        {
            // Legacy cleanup reads raw keys, including keys unknown to the current catalog.
            if (generation == 0) {
                return !key.starts_with("gem.") && !key.starts_with("sup.") && !key.starts_with(kNativeAttackPrefix);
            }
            if (generation != 1) return false;
            if (GemForms::FindContent(key) != nullptr) return true;
            return allowNativeKey && ParseSpellBindingId(key).has_value();
        }

        bool ValidNativeRootShape(std::uint8_t level, std::uint8_t sockets, std::size_t children) noexcept
        {
            return level >= 1 && level <= kMaxGemLevel && sockets <= kMaxGemSockets && children <= sockets;
        }

        std::optional<GemForms::GemExecution> ExecutionForKey(std::string_view key) noexcept
        {
            if (const auto attack = ParseAttackBindingId(key)) {
                switch (*attack) {
                case NativeAttackKind::MeleeStrike: return GemForms::GemExecution::S4;
                case NativeAttackKind::MeleeSlam: return GemForms::GemExecution::S5;
                case NativeAttackKind::BowShot: return GemForms::GemExecution::S7;
                }
            }
            if (const auto* content = GemForms::FindContent(key)) {
                return content->execution;
            }
            return std::nullopt;
        }

        [[nodiscard]] constexpr bool IsGen1SpellExecution(GemForms::GemExecution execution) noexcept
        {
            return execution == GemForms::GemExecution::S1 ||
                   execution == GemForms::GemExecution::S2 ||
                   execution == GemForms::GemExecution::S3;
        }

        bool ValidMetaContents(const GemInstance& root) noexcept
        {
            if (!GemForms::HoldsSkillGem(root.gemId)) return true;
            if (root.socketedGems.size() > root.socketCount || root.socketCount > Core::kMaxGemSockets) return false;
            bool found = false;
            for (const auto& child : root.socketedGems) {
                const auto* def = GemForms::FindContent(child.gemId);
                if (!def || !child.socketedGems.empty()) return false;
                if (def->execution == GemForms::GemExecution::S11) {
                    if (child.level != 1 || child.xp) return false;
                    continue;
                }
                if (found || !GemForms::AllowedMetaSkill(root.gemId, child.gemId) ||
                    !child.instanceId || child.instanceId == root.instanceId || !child.level ||
                    child.level > Core::kMaxGemLevel || child.socketCount > Core::kMaxGemSockets) return false;
                found = true;
            }
            return true;
        }

        bool ContainsLegacyGemKey(const GemInstance& gem, std::uint32_t depth = 0) noexcept
        {
            if (depth > kMaxGemDepth) {
                return false;
            }
            if (GemForms::FindLegacy(gem.gemId)) {
                return true;
            }
            const auto children = std::span(gem.socketedGems).first(
                std::min<std::size_t>(gem.socketedGems.size(), kMaxListLen));
            return std::ranges::any_of(children, [depth](const GemInstance& child) {
                return ContainsLegacyGemKey(child, depth + 1);
            });
        }

        bool WriteGemInstance(RecordBuffer* intfc, const Core::GemInstance& gem, std::uint32_t generation,
            std::uint32_t depth = 0, bool allowNativeKey = false)
        {
            if (gem.gemId.starts_with(kNativeAttackPrefix)) {
                if (generation != 1 || depth != 0 || !allowNativeKey || !IsNativeAttackId(gem.gemId) ||
                    !ValidNativeRootShape(gem.level, gem.socketCount, gem.socketedGems.size())) {
                    return false;
                }
                for (const auto& child : gem.socketedGems) {
                    const auto* content = GemForms::FindContent(child.gemId);
                    if (!content || content->execution != GemForms::GemExecution::S11 ||
                        child.level != 1 || child.xp != 0 || child.socketCount > kMaxGemSockets ||
                        !child.socketedGems.empty()) {
                        return false;
                    }
                }
            } else if (depth > kMaxGemDepth || !ValidGemKey(generation, gem.gemId, allowNativeKey)) {
                return false;
            }
            // 메타 자식 원본 주문은 판독기와 같은 정상 바이트만 쓴다(P0 계약 4.1). 어긋나면 다음 로드가 아니라
            // 지금 저장에서 실패로 드러나게 한다.
            if (depth > 0 && generation == 1 && GemForms::FindContent(gem.gemId) == nullptr &&
                (gem.level != 1 || gem.xp != 0 || gem.socketCount != 0 || !gem.socketedGems.empty())) {
                return false;
            }
            if (generation == 1 && !ValidMetaContents(gem)) return false;
            if (!intfc->WriteRecordData(&gem.instanceId, sizeof(gem.instanceId))) return false;
            if (!WriteString(intfc, gem.gemId)) return false;
            if (!intfc->WriteRecordData(&gem.level, sizeof(gem.level))) return false;
            if (!intfc->WriteRecordData(&gem.quality, sizeof(gem.quality))) return false;
            if (!intfc->WriteRecordData(&gem.xp, sizeof(gem.xp))) return false;
            if (!intfc->WriteRecordData(&gem.socketCount, sizeof(gem.socketCount))) return false;

            const auto childCount = static_cast<std::uint32_t>(std::min<std::size_t>(gem.socketedGems.size(), kMaxListLen));
            if (!intfc->WriteRecordData(&childCount, sizeof(childCount))) return false;
            const auto* content = generation == 1 && childCount > 0 ? GemForms::FindContent(gem.gemId) : nullptr;
            const bool allowNativeChildren = content && content->execution == GemForms::GemExecution::S10;
            for (std::uint32_t i = 0; i < childCount; ++i) {
                if (!WriteGemInstance(intfc, gem.socketedGems[i], generation, depth + 1, allowNativeChildren)) {
                    return false;
                }
            }
            return true;
        }

        bool WriteAffixList(RecordBuffer* intfc, const std::vector<Core::RolledAffix>& list)
        {
            return Core::WriteSaveAffixList(
                [intfc](const void* data, std::uint32_t size) { return intfc->WriteRecordData(data, size); }, list);
        }

        bool WritePoEItemRecordV2(RecordBuffer* intfc, const Core::PoEItemRecord& rec)
        {
            const auto rarityByte = static_cast<std::uint8_t>(rec.rarity);
            const auto slotGroupByte = static_cast<std::uint8_t>(rec.slotGroup);
            const auto defSubByte = static_cast<std::uint8_t>(rec.defenseSubtype);
            const std::uint8_t amuletByte = rec.isAmulet ? 1 : 0;
            bool ok = true;
            ok = ok && intfc->WriteRecordData(&rec.baseFormId, sizeof(rec.baseFormId));
            ok = ok && intfc->WriteRecordData(&rarityByte, sizeof(rarityByte));
            ok = ok && intfc->WriteRecordData(&rec.itemLevel, sizeof(rec.itemLevel));
            ok = ok && intfc->WriteRecordData(&slotGroupByte, sizeof(slotGroupByte));
            ok = ok && intfc->WriteRecordData(&defSubByte, sizeof(defSubByte));
            ok = ok && intfc->WriteRecordData(&amuletByte, sizeof(amuletByte));
            ok = ok && WriteString(intfc, rec.weaponTag);
            ok = ok && WriteAffixList(intfc, rec.affixes);
            // v2 확장: 고유 아이템 ID, 주얼 색상, 고정 임플리싯 어픽스
            ok = ok && WriteString(intfc, rec.uniqueId);
            ok = ok && intfc->WriteRecordData(&rec.jewelColor, sizeof(rec.jewelColor));
            ok = ok && WriteAffixList(intfc, rec.implicitAffixes);
            return ok;
        }

        template <class T>
        bool ReadPod(std::span<const std::uint8_t>& bytes, T& out)
        {
            if (bytes.size() < sizeof(T)) {
                return false;
            }
            std::memcpy(&out, bytes.data(), sizeof(T));
            bytes = bytes.subspan(sizeof(T));
            return true;
        }

        bool ReadString(std::span<const std::uint8_t>& bytes, std::string& out)
        {
            return ReadSaveString([&](void* data, std::uint32_t size) {
                if (bytes.size() < size) {
                    return false;
                }
                std::memcpy(data, bytes.data(), size);
                bytes = bytes.subspan(size);
                return true;
            }, out);
        }

        bool ReadTreeGeneration(std::uint32_t version, std::span<const std::uint8_t>& bytes, std::uint32_t& generation)
        {
            if (version == kLegacyTreeVersion) {
                generation = 0;
                return true;
            }
            return (version == kTreeVersion || version == kTreeChoiceVersion) && ReadPod(bytes, generation);
        }

        bool OwnsGrantedSkill(const PassiveTreeState& tree, std::uint32_t node, std::uint32_t effect)
        {
            // Waking Dream is a direct grant. No extra selection or fictitious vertex is stored in TREE.
            if (node == 50098) return effect == node && tree.ascendancyId == "asc.AcolyteofChayula" &&
                !tree.choiceSelections.contains(node) && !tree.attributeSelections.contains(node) &&
                std::ranges::binary_search(tree.allocatedNodes, node);
            const auto it = tree.choiceSelections.find(node);
            return it != tree.choiceSelections.end() && it->second == effect;
        }

        // 팩 참조 전 검사한다. v3의 목록을 잘라 저장하거나 일부만 복원하지 않는다.
        bool ValidChoiceRecord(const PassiveTreeState& tree)
        {
            if (tree.generation != 1 || tree.allocatedNodes.size() > kMaxTreeNodes ||
                !tree.masterySelections.empty() || tree.ascendancyMilestonesBitmask > 0xF ||
                tree.classSelected != !tree.classContentId.empty() ||
                (!tree.classSelected && (!tree.allocatedNodes.empty() || !tree.ascendancyId.empty())) ||
                (tree.classSelected && (!tree.classContentId.starts_with("cls.") || !IsValidStarterContentId(tree.classContentId))) ||
                (!tree.ascendancyId.empty() &&
                    (!tree.ascendancyId.starts_with("asc.") || !IsValidStarterContentId(tree.ascendancyId))) ||
                (tree.ascendancyId.empty() && !tree.choiceSelections.empty()) ||
                tree.attributeSelections.size() + tree.choiceSelections.size() > tree.allocatedNodes.size()) return false;
            std::uint32_t last = 0;
            for (const auto id : tree.allocatedNodes) {
                if (id <= last) return false;
                last = id;
            }
            const auto allocated = [&](const auto& pair) {
                return pair.second && std::ranges::binary_search(tree.allocatedNodes, pair.first);
            };
            if (!std::ranges::all_of(tree.attributeSelections, allocated)) return false;
            for (const auto& [parent, effect] : tree.enabledGrantedSkills) {
                if (!OwnsGrantedSkill(tree, parent, effect)) return false;
            }
            std::unordered_set<std::uint32_t> effects;
            for (const auto& choice : tree.choiceSelections) {
                if (!allocated(choice) || tree.attributeSelections.contains(choice.first) ||
                    !effects.insert(choice.second).second ||
                    std::ranges::binary_search(tree.allocatedNodes, choice.second)) return false;
            }
            return true;
        }
    }

    bool ReadTreeRecord(const RawSaveRecord& record, PassiveTreeState& out)
    {
        if (record.type != kRecordTree || record.bytes.size() > kMaxSaveRecordBytes) {
            return false;
        }
        std::span<const std::uint8_t> bytes = record.bytes;
        PassiveTreeState tree;
        if (!ReadTreeGeneration(record.version, bytes, tree.generation)) return false;
        const bool v3 = record.version == kTreeChoiceVersion;
        if (record.version == kLegacyTreeVersion) {
            std::uint8_t selected = 0;
            if (!ReadPod(bytes, selected) || !ReadPod(bytes, tree.classId)) return false;
            tree.classSelected = selected != 0;
        } else {
            auto classField = bytes;
            std::uint32_t marker = 0;
            if (!ReadPod(classField, marker)) return false;
            if (marker == kTreeClassSelectionMarker) {
                std::uint8_t selected = 0;
                bytes = classField;
                if (!ReadPod(bytes, selected) || selected > 1 || !ReadString(bytes, tree.classContentId)) return false;
                tree.classSelected = selected != 0;
                const bool hasContentId = !tree.classContentId.empty();
                if (tree.classSelected != hasContentId) return false;
            } else {
                if (v3 || !ReadString(bytes, tree.classContentId)) return false;
                tree.classSelected = !tree.classContentId.empty();
            }
        }
        if (!ReadString(bytes, tree.ascendancyId)) return false;

        std::uint32_t nodeCount = 0;
        if (!ReadPod(bytes, nodeCount) || nodeCount > kMaxTreeNodes) return false;
        tree.allocatedNodes.resize(nodeCount);
        for (auto& node : tree.allocatedNodes) {
            if (!ReadPod(bytes, node)) return false;
        }
        const auto readChoices = [&](auto& choices, std::uint32_t cap, bool rejectDuplicates) {
            std::uint32_t count = 0;
            if (!ReadPod(bytes, count) || count > cap) return false;
            std::uint32_t previous = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                std::uint32_t node = 0, choice = 0;
                if (!ReadPod(bytes, node) || !ReadPod(bytes, choice)) return false;
                if (v3 && node <= previous) return false;
                previous = node;
                auto [entry, inserted] = choices.try_emplace(node, choice);
                if (!inserted) {
                    if (rejectDuplicates) return false;
                    entry->second = choice;
                }
            }
            return true;
        };
        if (record.version != kLegacyTreeVersion && !readChoices(tree.attributeSelections, kMaxTreeNodes, true)) return false;
        if (!readChoices(tree.masterySelections, kMaxListLen, false) ||
            !ReadPod(bytes, tree.bossKillCount) || !ReadPod(bytes, tree.dragonKillCount) ||
            !ReadPod(bytes, tree.ascendancyMilestonesBitmask) ||
            (v3 && (!readChoices(tree.choiceSelections, nodeCount, true) || !ValidChoiceRecord(tree))) ||
            !bytes.empty()) {
            return false;
        }
        tree.ascendancyMilestonesBitmask &= 0xFu;
        out = std::move(tree);
        return true;
    }

    bool ReadGrantedSkillRecord(const SaveRecordBatch& batch, PassiveTreeState& tree)
    {
        // 선택이 있어도 켜지 않은 스킬은 기록하지 않는다. TREE와 GRNT의 순서에는 의존하지 않는다.
        decltype(tree.enabledGrantedSkills) pending;
        for (const auto& record : batch.records) {
            if (record.type != kRecordGrantedSkills) continue;
            if (!pending.empty() || tree.generation != 1 || record.version != kGrantedSkillsVersion) return false;
            std::span<const std::uint8_t> bytes = record.bytes;
            std::uint32_t count = 0, previous = 0;
            if (!ReadPod(bytes, count) || !count || count > kMaxTreeNodes || count > tree.allocatedNodes.size()) return false;
            for (std::uint32_t i = 0; i < count; ++i) {
                std::uint32_t parent = 0, effect = 0;
                if (!ReadPod(bytes, parent) || !ReadPod(bytes, effect) || parent <= previous || !effect) return false;
                if (!OwnsGrantedSkill(tree, parent, effect)) return false;
                pending.emplace(parent, effect);
                previous = parent;
            }
            if (!bytes.empty()) return false;
        }
        tree.enabledGrantedSkills = std::move(pending);
        return true;
    }

    std::string_view SkillInputName(SkillInputSlot input) noexcept
    {
        switch (input) {
        case SkillInputSlot::NormalAttack: return "NormalAttack";
        case SkillInputSlot::PowerAttack: return "PowerAttack";
        case SkillInputSlot::PowerAttackHold: return "PowerAttackHold";
        case SkillInputSlot::BowRelease: return "BowRelease";
        case SkillInputSlot::ComboLeft: return "ComboLeft";
        case SkillInputSlot::ComboRight: return "ComboRight";
        case SkillInputSlot::ShoutKey: return "ShoutKey";
        case SkillInputSlot::Count: break;
        }
        return "Unknown";
    }

    bool CanAssignGemToInput(SkillInputSlot input, std::string_view gemId, const DataPack* pack) noexcept
    {
        const auto execution = ExecutionForKey(gemId);
        switch (input) {
        case SkillInputSlot::NormalAttack:
            return execution == GemForms::GemExecution::S4;
        case SkillInputSlot::PowerAttack:
            return execution == GemForms::GemExecution::S5;
        case SkillInputSlot::PowerAttackHold:
            return execution == GemForms::GemExecution::S12;
        case SkillInputSlot::BowRelease:
            return execution == GemForms::GemExecution::S7;
        case SkillInputSlot::ComboLeft:
        case SkillInputSlot::ComboRight:
            // 손에 드는 주문은 왼손과 오른손이 이미 버튼이다.
            return PowerKindOf(gemId) != PowerKind::None || execution == GemForms::GemExecution::S4 || execution == GemForms::GemExecution::S5 ||
                execution == GemForms::GemExecution::S7;
        case SkillInputSlot::ShoutKey:
            if (execution == GemForms::GemExecution::S13) {
                return true;
            }
            // Automatic retaliations can have additional effects but have no manual input.
            if (execution != GemForms::GemExecution::S8 || gemId == "gem.WindDancer" || gemId == "gem.MagmaBarrier") {
                return false;
            }
            if (pack && pack->Generation() == 1) {
                const auto* def = pack->FindGem(std::string(gemId), 1);
                if (!def) {
                    return false;
                }
                return std::ranges::any_of(def->additionalEffects, [](const AdditionalSkillEffectDefinition& eff) {
                    return !eff.isSupport;
                });
            }
            return gemId == "gem.IronWard";
        case SkillInputSlot::Count:
            return false;
        }
        return false;
    }

    std::vector<ClearedInputAssignment> SanitizeInputAssignments(
        InputAssignments& assignments,
        const std::array<SkillSlot, kSkillSlotCount>& slots,
        const DataPack* pack)
    {
        std::vector<ClearedInputAssignment> cleared;
        for (std::size_t i = 0; i < kSkillInputCount; ++i) {
            const auto slotIdx = assignments[i];
            if (slotIdx == kUnassignedSkillSlot) {
                continue;
            }
            const auto input = static_cast<SkillInputSlot>(i);
            if (slotIdx >= kSkillSlotCount) {
                assignments[i] = kUnassignedSkillSlot;
                cleared.push_back({ input, slotIdx, {}, "범위 밖 칸 번호" });
                continue;
            }
            const auto& slot = slots[slotIdx];
            if (!slot.occupied) {
                assignments[i] = kUnassignedSkillSlot;
                cleared.push_back({ input, slotIdx, {}, "빈 칸" });
                continue;
            }
            if (!CanAssignGemToInput(input, slot.gem.gemId, pack)) {
                assignments[i] = kUnassignedSkillSlot;
                cleared.push_back({ input, slotIdx, slot.gem.gemId, "입력과 맞지 않는 실행 종류" });
                continue;
            }
            // 조합이 생기기 전의 저장은 두 자리에 같은 칸을 둘 수 있었다.
            if (IsComboInput(input) && std::ranges::count(assignments, slotIdx) > 1) {
                assignments[i] = kUnassignedSkillSlot;
                cleared.push_back({ input, slotIdx, slot.gem.gemId, "다른 입력에도 배정한 칸" });
            }
        }
        return cleared;
    }

    std::vector<ClearedInputAssignment> SanitizeInputAssignments(
        Runtime::PersistentState& state,
        const DataPack* pack)
    {
        return SanitizeInputAssignments(state.inputAssignments, state.slots, pack);
    }

    std::size_t ClearInputAssignmentsForSlot(InputAssignments& assignments, std::uint8_t slotIndex) noexcept
    {
        if (slotIndex >= kSkillSlotCount) {
            return 0;
        }
        std::size_t cleared = 0;
        for (auto& assigned : assignments) {
            if (assigned == slotIndex) {
                assigned = kUnassignedSkillSlot;
                ++cleared;
            }
        }
        return cleared;
    }

    std::size_t ClearInputAssignmentsForSlot(Runtime::PersistentState& state, std::uint8_t slotIndex) noexcept
    {
        return ClearInputAssignmentsForSlot(state.inputAssignments, slotIndex);
    }

    namespace
    {
        bool ReadGemTree(std::span<const std::uint8_t>& bytes, GemInstance& out, GemKeyValidation* validation,
            std::uint32_t depth = 0, std::optional<GemForms::GemExecution> parentExecution = std::nullopt,
            bool allowNativeRoot = false, std::string_view parentId = {})
        {
            if (depth > kMaxGemDepth) {
                return false;
            }
            if (!ReadPod(bytes, out.instanceId)) return false;
            if (!ReadString(bytes, out.gemId)) return false;
            if (validation && validation->generation == 0 && out.gemId.starts_with(kNativeAttackPrefix)) {
                validation->valid = false;
                return false;
            }

            std::uint8_t rawLevel = 0;
            std::uint8_t rawSocketCount = 0;
            if (!ReadPod(bytes, rawLevel)) return false;
            if (!ReadPod(bytes, out.quality)) return false;
            if (!ReadPod(bytes, out.xp)) return false;
            if (!ReadPod(bytes, rawSocketCount)) return false;

            std::uint32_t childCount = 0;
            if (!ReadPod(bytes, childCount) || childCount > kMaxListLen) {
                return false;
            }

            // 세대 1 판정은 보정(클램프) 전 원래 바이트로 수행한다(P0 계약 4.1, 결정 269·274).
            std::optional<GemForms::GemExecution> currentExecution;
            if (validation) {
                if (validation->generation == 1) {
                    if (!validation->allowDevelopmentGems && GemForms::DevelopmentOnly(out.gemId))
                        validation->valid = false;
                    const bool isNativeSpell = ParseSpellBindingId(out.gemId).has_value();
                    const auto nativeAttack = ParseAttackBindingId(out.gemId);
                    const bool isNativeRoot = (isNativeSpell || nativeAttack) && depth == 0 && allowNativeRoot;
                    const bool isNativeMetaChild = isNativeSpell && parentExecution == GemForms::GemExecution::S10;
                    if (isNativeRoot) {
                        // 원본 주문·공격 루트는 일반 스킬처럼 보조(S11) 자식만 허용한다.
                        currentExecution = isNativeSpell ? GemForms::GemExecution::S1 : ExecutionForKey(out.gemId);
                        if (!ValidNativeRootShape(rawLevel, rawSocketCount, childCount)) {
                            validation->valid = false;
                        }
                    } else if (isNativeMetaChild) {
                        if (rawLevel != 1 || out.xp != 0 || rawSocketCount != 0 || childCount != 0) {
                            validation->valid = false;
                        }
                    } else if (const auto* content = GemForms::FindContent(out.gemId)) {
                        currentExecution = content->execution;
                        const bool isSupport = *currentExecution == GemForms::GemExecution::S11;
                        const bool isSpell = IsGen1SpellExecution(*currentExecution);

                        if (rawLevel < 1 || rawLevel > Core::kMaxGemLevel) {
                            validation->valid = false;
                        }
                        if (rawSocketCount > Core::kMaxGemSockets) {
                            validation->valid = false;
                        }
                        if (childCount > rawSocketCount) {
                            validation->valid = false;
                        }
                        if (isSupport && (rawLevel != 1 || out.xp != 0 || childCount != 0)) {
                            validation->valid = false;
                        }
                        if (depth > 0) {
                            if (!parentExecution) {
                                validation->valid = false;
                            } else if (*parentExecution == GemForms::GemExecution::S10) {
                                // Preserve the legacy S10 reader. Only the two named parents accept a skill by id.
                                if (!isSpell && !isSupport && !GemForms::AllowedMetaSkill(parentId, out.gemId)) {
                                    validation->valid = false;
                                }
                                if (isSpell && childCount != 0) {
                                    validation->valid = false;
                                }
                            } else if (*parentExecution == GemForms::GemExecution::S11) {
                                validation->valid = false;
                            } else {
                                // The named mark slot in Pounce is the only S13 exception.
                                if (!isSupport && !GemForms::AllowedMetaSkill(parentId, out.gemId)) {
                                    validation->valid = false;
                                }
                            }
                        }
                    } else {
                        validation->valid = false;
                    }
                } else if (!ValidGemKey(validation->generation, out.gemId)) {
                    validation->valid = false;
                }
            }

            out.level = static_cast<std::uint8_t>(std::clamp<std::uint32_t>(rawLevel, 1, Core::kMaxGemLevel));
            out.socketCount = static_cast<std::uint8_t>(std::min<std::uint32_t>(rawSocketCount, Core::kMaxGemSockets));

            out.socketedGems.clear();
            out.socketedGems.reserve(childCount);
            for (std::uint32_t i = 0; i < childCount; ++i) {
                Core::GemInstance child;
                if (!ReadGemTree(bytes, child, validation, depth + 1, currentExecution, false, out.gemId)) {
                    return false;
                }
                out.socketedGems.push_back(std::move(child));
            }
            if (validation && validation->generation == 1 && !ValidMetaContents(out)) validation->valid = false;
            return true;
        }
    }

    bool ReadGemInstance(std::span<const std::uint8_t>& bytes, GemInstance& out)
    {
        return ReadGemTree(bytes, out, nullptr);
    }

    bool ReadGemKeysRecord(const RawSaveRecord& record, std::vector<Runtime::TrackedGemEntry>& out,
        GemKeyValidation* validation)
    {
        const bool strict = record.version == kGemKeysVersion || record.version == kGemKeysV3Version;
        if (record.type != kRecordGemKeys || (!strict && record.version != kLegacyGemKeysVersion)) return false;
        std::span<const std::uint8_t> bytes = record.bytes;
        std::uint32_t count = 0;
        if (!ReadPod(bytes, count) || count > kMaxListLen) return false;
        GemKeyValidation localValidation{ strict ? 1u : 0u };
        GemKeyValidation* effectiveValidation = validation ? validation : &localValidation;
        std::vector<Runtime::TrackedGemEntry> entries;
        entries.reserve(count);
        bool complete = true;
        for (std::uint32_t i = 0; i < count; ++i) {
            Runtime::TrackedGemEntry entry{};
            std::uint8_t worldByte = 0;
            if (!ReadPod(bytes, entry.key.ownerFormId) || !ReadPod(bytes, entry.key.uniqueId) ||
                !ReadPod(bytes, worldByte) || !ReadGemTree(bytes, entry.gem, effectiveValidation) ||
                (record.version == kGemKeysV3Version &&
                    (!ReadString(bytes, entry.appliedName) || !IsValidGen1SaveName(entry.appliedName)))) {
                complete = false;
                break;
            }
            if (strict && worldByte > 1) {
                // 세대 1은 0(가방)·1(바닥)만 받는다.
                complete = false;
                break;
            }
            entry.isWorld = worldByte != 0;
            entries.push_back(std::move(entry));
        }
        if (strict && (!complete || !bytes.empty() || (!validation && !localValidation.valid))) {
            return false;
        }
        out = std::move(entries);
        return complete;
    }

    bool ReadLegacyCoreV2Front(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& tmp)
    {
        std::uint8_t starterByte = 0;
        if (!ReadPod(bytes, tmp.exileLevel) || !ReadPod(bytes, tmp.exileXp) ||
            !ReadPod(bytes, tmp.unallocatedPassivePoints) || !ReadString(bytes, tmp.className) ||
            !ReadPod(bytes, starterByte) || !ReadPod(bytes, tmp.nextGemInstanceId) ||
            !ReadPod(bytes, tmp.appliedHealthDelta) || !ReadPod(bytes, tmp.appliedMagickaDelta)) {
            return false;
        }
        tmp.starterGemsGiven = starterByte != 0;
        return true;
    }

    namespace
    {
        bool ReadCoreSlots(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& tmp,
            GemKeyValidation* validation)
        {
            std::uint32_t slotCount = 0;
            if (!ReadPod(bytes, slotCount) || slotCount > kSkillSlotCount) {
                return false;
            }
            for (std::uint32_t i = 0; i < slotCount; ++i) {
                std::uint8_t occupiedByte = 0;
                std::int8_t linked = -1;
                if (!ReadPod(bytes, occupiedByte) || !ReadPod(bytes, linked)) {
                    return false;
                }
                if (validation && validation->generation == 1 && linked != -1) {
                    // 세대 1은 보정 전 원래 바이트의 linkedAttackSlot이 -1만 허용한다(P0 계약 4.1, 결정 274).
                    validation->valid = false;
                }
                auto& slot = tmp.slots[i];
                slot.slotIndex = static_cast<std::uint8_t>(i);
                slot.occupied = occupiedByte != 0;
                slot.linkedAttackSlot = (linked >= 0 && linked < static_cast<std::int8_t>(kSkillSlotCount)) ? linked : -1;
                if (slot.occupied && !ReadGemTree(bytes, slot.gem, validation, 0, std::nullopt, true)) {
                    return false;
                }
            }
            return true;
        }

        bool ReadCorePayload(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& tmp, std::uint32_t version)
        {
            const bool strict = IsGen1CoreVersion(version);
            GemKeyValidation validation{ strict ? 1u : 0u };
            if (!ReadLegacyCoreV2Front(bytes, tmp) ||
                !ReadCoreSlots(bytes, tmp, &validation)) {
                return false;
            }
            if (version == kCoreVersion) {
                if (!ReadPod(bytes, tmp.inputAssignments)) {
                    return false;
                }
                if (!std::ranges::all_of(tmp.inputAssignments, IsValidInputSlotByte)) {
                    return false;
                }
            }
            const bool finiteHealth = std::isfinite(tmp.appliedHealthDelta);
            const bool finiteMagicka = std::isfinite(tmp.appliedMagickaDelta);
            if (strict && (!bytes.empty() || !finiteHealth || !finiteMagicka || !validation.valid)) {
                return false;
            }

            tmp.exileLevel = std::clamp(tmp.exileLevel, 1u, kMaxExileLevel);
            tmp.nextGemInstanceId = std::max<std::uint64_t>(tmp.nextGemInstanceId, 1);
            if (!finiteHealth) tmp.appliedHealthDelta = 0.0;
            if (!finiteMagicka) tmp.appliedMagickaDelta = 0.0;
            return true;
        }
    }

    bool ReadLegacyCoreV2Slots(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& tmp)
    {
        return ReadCoreSlots(bytes, tmp, nullptr);
    }

    bool ReadCoreV2(std::span<const std::uint8_t>& bytes, Runtime::PersistentState& tmp)
    {
        return ReadCorePayload(bytes, tmp, kLegacyCoreVersion);
    }

    bool ReadCoreRecord(const RawSaveRecord& record, Runtime::PersistentState& out)
    {
        if (record.type != kRecordCore ||
            (record.version != kLegacyCoreVersion && !IsGen1CoreVersion(record.version))) {
            return false;
        }
        std::span<const std::uint8_t> bytes = record.bytes;
        Runtime::PersistentState state;
        if (!ReadCorePayload(bytes, state, record.version)) {
            return false;
        }
        out = std::move(state);
        return true;
    }

    bool ReadGearHeader(std::uint32_t version, std::span<const std::uint8_t>& bytes, GearHeader& out)
    {
        if (version != kLegacyGearVersion && version != kGearVersion) {
            return false;
        }
        GearHeader gear;
        if (!ReadPod(bytes, gear.ring2Key.ownerFormId) || !ReadPod(bytes, gear.ring2Key.uniqueId) ||
            !ReadPod(bytes, gear.ring2BaseFormId) || !ReadPod(bytes, gear.beltKey.ownerFormId) ||
            !ReadPod(bytes, gear.beltKey.uniqueId) || !ReadPod(bytes, gear.beltBaseFormId) ||
            !ReadPod(bytes, gear.charmCount) || gear.charmCount > gear.charms.size()) {
            return false;
        }
        for (std::uint32_t index = 0; index < gear.charmCount; ++index) {
            auto& charm = gear.charms[index];
            if (!ReadPod(bytes, charm.occupied) || !ReadPod(bytes, charm.kind) || !ReadPod(bytes, charm.charges)) {
                return false;
            }
        }
        if (!ReadPod(bytes, gear.jewelCount) || gear.jewelCount > kMaxSocketedJewels ||
            (version == kGearVersion && !ReadPod(bytes, gear.jewelGeneration))) {
            return false;
        }
        out = gear;
        return true;
    }

    namespace
    {
        bool ReadEmptyLegacyItems(const RawSaveRecord& record)
        {
            std::span<const std::uint8_t> bytes = record.bytes;
            std::uint8_t starterCurrency = 0;
            std::uint32_t count = 0;
            return record.version == kItemsVersion &&
                ReadPod(bytes, starterCurrency) && starterCurrency <= 1 &&
                ReadPod(bytes, count) && count == 0 && bytes.empty();
        }

        bool ReadEmptyLegacyGear(const RawSaveRecord& record)
        {
            std::span<const std::uint8_t> bytes = record.bytes;
            GearHeader gear;
            return record.version == kGearVersion &&
                ReadGearHeader(record.version, bytes, gear) && bytes.empty() &&
                gear.ring2Key == InventoryItemKey{} && gear.ring2BaseFormId == 0 &&
                gear.beltKey == InventoryItemKey{} && gear.beltBaseFormId == 0 &&
                gear.jewelCount == 0 &&
                std::ranges::all_of(gear.charms, [](const auto& charm) { return charm.occupied == 0; });
        }
    }

    bool ReadGen1EquipmentRecords(const SaveRecordBatch& batch, std::uint32_t treeGeneration,
        Gen1EquipmentState& out, std::string_view* error)
    {
        const auto reject = [&](std::string_view message) {
            if (error) {
                *error = message;
            }
            return false;
        };
        if (!batch.complete) {
            return reject("모드 기록 수집이 불완전합니다.");
        }
        Gen1EquipmentState equipment;
        equipment.gear.treeGeneration = treeGeneration;
        bool sawItems = false;
        bool sawGear = false;
        for (const auto& record : batch.records) {
            if (record.type == kRecordItems) {
                if (sawItems) {
                    return reject("ITEM 레코드가 중복되었습니다.");
                }
                sawItems = true;
                if (record.version == kItemsV3Version || record.version == kItemsV4Version) {
                    if (!ReadGen1ItemsRecord(record.bytes, equipment.items, record.version == kItemsV4Version)) {
                        return reject("ITEM v3/v4 레코드를 온전히 읽을 수 없습니다.");
                    }
                } else if (!ReadEmptyLegacyItems(record)) {
                    return reject("세대 1은 빈 ITEM v2 또는 온전한 ITEM v3/v4 레코드만 받습니다.");
                }
            } else if (record.type == kRecordGear) {
                if (sawGear) {
                    return reject("GEAR 레코드가 중복되었습니다.");
                }
                sawGear = true;
                if (record.version == kGearV3Version || record.version == kGearV4Version) {
                    if (!ReadGen1GearRecord(record.bytes, equipment.gear, record.version == kGearV4Version)) {
                        return reject("GEAR v3/v4 레코드를 온전히 읽을 수 없습니다.");
                    }
                    if (!equipment.gear.jewels.empty() && equipment.gear.treeGeneration != treeGeneration) {
                        return reject("GEAR 소켓 주얼과 패시브 트리의 세대가 다릅니다.");
                    }
                } else if (!ReadEmptyLegacyGear(record)) {
                    return reject("세대 1은 빈 GEAR v2 또는 온전한 GEAR v3/v4 레코드만 받습니다.");
                }
            }
        }
        out = std::move(equipment);
        if (error) {
            *error = {};
        }
        return true;
    }

    bool IsValidStarterContentId(std::string_view id) noexcept
    {
        if (id.empty() || id.size() > kMaxStarterContentIdBytes) {
            return false;
        }
        const auto dot = id.find('.');
        if (dot == std::string_view::npos || dot == 0 || dot + 1 >= id.size()) {
            return false;
        }
        for (std::size_t i = 0; i < dot; ++i) {
            const auto ch = static_cast<unsigned char>(id[i]);
            if (ch < 'a' || ch > 'z') {
                return false;
            }
        }
        for (std::size_t i = dot + 1; i < id.size(); ++i) {
            const auto ch = static_cast<unsigned char>(id[i]);
            const bool alpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            const bool digit = ch >= '0' && ch <= '9';
            if (!alpha && !digit && ch != '.' && ch != '_') {
                return false;
            }
        }
        return true;
    }

    bool ReadStarterRecord(const RawSaveRecord& record, std::vector<std::string>& out,
        std::vector<std::uint64_t>* instances)
    {
        const bool choices = record.version == kStarterChoiceVersion;
        if (record.type != kRecordStarter || (!choices && record.version != kStarterVersion) ||
            record.bytes.size() > kMaxSaveRecordBytes) {
            return false;
        }
        std::span<const std::uint8_t> bytes = record.bytes;
        std::uint32_t count = 0;
        if (!ReadPod(bytes, count) || count > (choices ? 2u : kMaxStarterGrantedIds)) {
            return false;
        }
        std::vector<std::uint64_t> keys;
        std::vector<std::string> ids;
        ids.reserve(count);
        for (std::uint32_t i = 0; i < count; ++i) {
            std::string id;
            if (!ReadString(bytes, id) || !IsValidStarterContentId(id)) {
                return false;
            }
            if (choices) {
                std::uint64_t key = 0;
                if (!ReadPod(bytes, key)) return false;
                keys.push_back(key);
            }
            ids.push_back(std::move(id));
        }
        if (!bytes.empty()) {
            return false;
        }
        std::unordered_set<std::string_view> seen;
        seen.reserve(ids.size());
        for (const auto& id : ids) {
            if (!seen.insert(id).second) {
                return false;
            }
        }
        if (choices && !ValidStarterChoices(ids, keys)) return false;
        if (instances) *instances = std::move(keys);
        out = std::move(ids);
        return true;
    }

    bool AreValidPlayerRateDeltas(PlayerRateDeltas deltas) noexcept
    {
        const auto valid = [](double value) {
            return std::isfinite(value) && std::abs(value) <= std::numeric_limits<float>::max();
        };
        return valid(deltas.speedMult) && valid(deltas.magickaRateMult);
    }

    std::optional<PlayerRateDeltas> ReadPlayerRateRecord(const RawSaveRecord& record) noexcept
    {
        if (record.type != kRecordPlayerRates || record.version != kPlayerRatesVersion) {
            return std::nullopt;
        }
        std::span<const std::uint8_t> bytes = record.bytes;
        PlayerRateDeltas deltas;
        if (!ReadPod(bytes, deltas.speedMult) || !ReadPod(bytes, deltas.magickaRateMult) ||
            !bytes.empty() || !AreValidPlayerRateDeltas(deltas)) {
            return std::nullopt;
        }
        return deltas;
    }

    std::optional<PlayerRateDeltas> ReadPlayerRates(const SaveRecordBatch& batch) noexcept
    {
        const auto record = std::ranges::find(batch.records, kRecordPlayerRates, &RawSaveRecord::type);
        if (record == batch.records.end()) {
            return PlayerRateDeltas{};
        }
        if (std::find_if(std::next(record), batch.records.end(), [](const auto& next) {
            return next.type == kRecordPlayerRates;
        }) != batch.records.end()) {
            return std::nullopt;
        }
        return ReadPlayerRateRecord(*record);
    }

    float ComputePlayerRateDelta(double observed, double applied, double multiplier) noexcept
    {
        if (!std::isfinite(observed) || !std::isfinite(applied) || !std::isfinite(multiplier)) {
            return 0.0f;
        }
        const double baseline = std::max(0.0, observed - applied);
        const double change = baseline * (std::max(0.0, multiplier) - 1.0) - applied;
        return std::abs(change) <= std::numeric_limits<float>::max() ? static_cast<float>(change) : 0.0f;
    }

    PlayerRateReconciliation ReconcilePlayerRates(double speedMult, double magickaRateMult,
        PlayerRateDeltas applied, double speedFactor, double magickaRateFactor, double speedOffset) noexcept
    {
        constexpr double tolerance = 0.0001;
        const auto change = [](double observed, double previous, double factor) {
            const float next = ComputePlayerRateDelta(observed, previous, factor);
            return std::abs(next) > tolerance ? next : 0.0f;
        };
        const double correction = ComputePlayerRateDelta(speedMult + speedOffset, applied.speedMult, speedFactor) + speedOffset;
        const float speed = std::abs(correction) > tolerance ? static_cast<float>(correction) : 0.0f;
        const float magicka = change(magickaRateMult, applied.magickaRateMult, magickaRateFactor);
        return { speed, magicka, { applied.speedMult + speed, applied.magickaRateMult + magicka } };
    }

    bool IsFromOtherBuild(const SaveRecordBatch& batch, const SaveGeneration& pack)
    {
        const auto record = std::ranges::find(batch.records, kRecordGeneration, &RawSaveRecord::type);
        if (record == batch.records.end()) {
            return false;
        }
        const auto saved = ReadGenerationRecord(record->version, record->bytes);
        return saved.status == GenerationRecordStatus::Valid && saved.value.game == pack.game &&
            saved.value.contentGeneration == pack.contentGeneration &&
            saved.value.gameVersion == pack.gameVersion && saved.value.buildId != pack.buildId;
    }

    SaveDecision DecideSave(const SaveRecordBatch& batch, bool isNewGame, const SaveGeneration& pack,
        std::optional<std::uint32_t> activeTreeGeneration)
    {
        if (!batch.complete) {
            return { SaveDisposition::Preserve, "모드 기록 수집이 불완전합니다." };
        }
        if (!isNewGame && !ReadPlayerRates(batch)) {
            return { SaveDisposition::Preserve, "PRAT 레코드의 플레이어 속도·매지카 재생 보정치를 복원할 수 없습니다." };
        }
        SaveGenerationInput input{
            .isNewGame = isNewGame,
            .generation = {},
            .migration = {},
            .packGame = pack.game,
            .packGeneration = pack.contentGeneration
        };
        for (const auto& record : batch.records) {
            if (!isNewGame && record.type == kRecordItems &&
                record.version != kLegacyItemsVersion && record.version != kItemsVersion &&
                record.version != kItemsV3Version && record.version != kItemsV4Version) {
                return { SaveDisposition::Preserve, "알 수 없는 ITEM 레코드 판입니다." };
            }
            if (!isNewGame && record.type == kRecordGear &&
                record.version != kLegacyGearVersion && record.version != kGearVersion &&
                record.version != kGearV3Version && record.version != kGearV4Version) {
                return { SaveDisposition::Preserve, "알 수 없는 GEAR 레코드 판입니다." };
            }
            if (record.type == kRecordGeneration) {
                if (input.generation.status == GenerationRecordStatus::Missing) {
                    input.generation = ReadGenerationRecord(record.version, record.bytes);
                } else {
                    input.generation.status = GenerationRecordStatus::Damaged;
                }
                continue;
            }
            if (record.type == kRecordMigration) {
                if (input.migration.status != MigrationRecordStatus::Missing) {
                    input.migration.status = MigrationRecordStatus::Damaged;
                } else {
                    auto migration = ReadMigrationRecord(record.version, record.bytes);
                    auto& state = migration.state;
                    input.migration = { migration.status, std::move(state.sourceGame), state.sourceGeneration,
                        std::move(state.targetGame), state.targetGeneration };
                }
                continue;
            }
            input.hasOtherRecords = true;
            if (input.packGeneration != 0 && !input.hasIntactCoreV2Front &&
                record.type == kRecordCore && record.version == kLegacyCoreVersion) {
                std::span<const std::uint8_t> bytes = record.bytes;
                Runtime::PersistentState core;
                input.hasIntactCoreV2Front = ReadLegacyCoreV2Front(bytes, core);
            }
        }
        if (!isNewGame && input.generation.status == GenerationRecordStatus::Missing &&
            std::ranges::any_of(batch.records, [](const auto& record) {
                return record.type == kRecordCore && record.version > kLegacyCoreVersion;
            })) {
            return { SaveDisposition::Preserve, "세대 기록(GENR)이 없는 CORE v3 이상 세이브입니다." };
        }
        const auto decision = DecideSaveGeneration(input);
        // Never clean up or migrate a pre-existing world in an isolated development build.
        if (!isNewGame && pack.gameVersion == "1.0-dev" &&
            decision.disposition != SaveDisposition::Normal)
            return { SaveDisposition::Preserve, "1.0 시험판은 다른 저장을 정리하거나 이전하지 않습니다." };
        if (isNewGame) {
            return decision;
        }
        if (decision.disposition != SaveDisposition::Preserve) {
            const auto generation = input.generation.status == GenerationRecordStatus::Valid
                ? input.generation.value.contentGeneration : 0;
            GemKeyValidation keys{ generation, true, AllowsRain(input.generation.value) };
            bool sawGemKeys = false;
            for (const auto& record : batch.records) {
                if (generation == 0 && ((record.type == kRecordItems && record.version >= kItemsV3Version) ||
                        (record.type == kRecordGear && record.version >= kGearV3Version))) {
                    return { SaveDisposition::Preserve, "세대 0 세이브에 세대 1 전용 ITEM 또는 GEAR 레코드가 있습니다." };
                }
                if (record.type == kRecordGemKeys) {
                    const bool supported = generation == 0 ? record.version == kLegacyGemKeysVersion :
                        (record.version == kGemKeysVersion || record.version == kGemKeysV3Version);
                    if (!supported || (generation != 0 && sawGemKeys)) {
                        return { SaveDisposition::Preserve, "세이브 세대와 GKEY 레코드 판 또는 개수가 맞지 않습니다." };
                    }
                    sawGemKeys = true;
                    std::vector<Runtime::TrackedGemEntry> entries;
                    if (!ReadGemKeysRecord(record, entries, &keys) && generation != 0) {
                        return { SaveDisposition::Preserve, "세대 1 GKEY 레코드를 온전히 읽지 못했습니다." };
                    }
                } else if (record.type == kRecordCore &&
                           (generation == 0 ? record.version == kLegacyCoreVersion : IsGen1CoreVersion(record.version))) {
                    std::span<const std::uint8_t> bytes = record.bytes;
                    Runtime::PersistentState state;
                    if (ReadLegacyCoreV2Front(bytes, state)) {
                        (void)ReadCoreSlots(bytes, state, &keys);
                    }
                }
            }
            if (!keys.valid) {
                return { SaveDisposition::Preserve, "CORE 또는 GKEY의 젬 키·트리 구조가 세이브 세대 규칙과 맞지 않습니다." };
            }
            if (generation == 1 && !sawGemKeys) {
                return { SaveDisposition::Preserve, "세대 1 세이브에 필수 GKEY v2/v3 레코드가 없습니다." };
            }
        }
        const bool normal = decision.disposition == SaveDisposition::Normal;
        const bool legacyCleanup = decision.disposition == SaveDisposition::CleanupFromLegacy;
        const bool needsGenerationRecords = normal && pack.contentGeneration != 0;
        const bool choiceTree = UsesTreeChoices(pack.contentGeneration, pack.gameVersion);
        if (needsGenerationRecords) {
            const auto& source = input.generation.value;
            if (pack.contentGeneration == 1 && source.gameVersion != pack.gameVersion) {
                return { SaveDisposition::Preserve, "세이브와 현재 팩의 PoE2 버전이 다릅니다. 원본을 보존합니다." };
            }
            if (std::ranges::find(batch.records, kRecordPlayerRates, &RawSaveRecord::type) == batch.records.end()) {
                return { SaveDisposition::Preserve, "세대 1 이상 세이브에 필수 PRAT 레코드가 없습니다." };
            }
            const auto core = std::ranges::find(batch.records, kRecordCore, &RawSaveRecord::type);
            Runtime::PersistentState decoded;
            if (core == batch.records.end() || !IsGen1CoreVersion(core->version) ||
                std::ranges::find_if(std::next(core), batch.records.end(), [](const auto& record) {
                    return record.type == kRecordCore;
                }) != batch.records.end() || !ReadCoreRecord(*core, decoded)) {
                return { SaveDisposition::Preserve, "세대 1 이상 세이브에 온전한 CORE v3 또는 v4 레코드가 하나 있어야 합니다." };
            }
            const auto starter = std::ranges::find(batch.records, kRecordStarter, &RawSaveRecord::type);
            if (starter == batch.records.end() ||
                std::ranges::find_if(std::next(starter), batch.records.end(), [](const auto& record) {
                    return record.type == kRecordStarter;
                }) != batch.records.end() || !ReadStarterRecord(*starter, decoded.starterGrantedIds, &decoded.starterInstances)
                || !ValidStarterSequence(decoded)) {
                return { SaveDisposition::Preserve, "세대 1 이상 세이브에 온전한 STRT v1 또는 v2 레코드가 하나 있어야 합니다." };
            }
        }
        if (normal || legacyCleanup) {
            const auto expected = legacyCleanup ? 0u : activeTreeGeneration.value_or(pack.contentGeneration);
            if (needsGenerationRecords) {
                Gen1EquipmentState equipment;
                std::string_view error;
                if (!ReadGen1EquipmentRecords(batch, expected, equipment, &error)) {
                    return { SaveDisposition::Preserve, std::string(error) };
                }
            }
            bool sawTree = false;
            for (const auto& record : batch.records) {
                if (record.type == kRecordTree) {
                    PassiveTreeState tree;
                    if (sawTree || (record.version == kTreeChoiceVersion) != (needsGenerationRecords && choiceTree) ||
                        (needsGenerationRecords && !choiceTree && record.version != kTreeVersion) ||
                        !ReadTreeRecord(record, tree) || !ReadGrantedSkillRecord(batch, tree)) {
                        return { SaveDisposition::Preserve, "TREE 레코드가 중복되었거나 온전히 읽을 수 없습니다." };
                    }
                    if (tree.generation != expected) {
                        return { SaveDisposition::Preserve, legacyCleanup
                            ? "PoE1 정리 대상의 TREE 레코드가 세대 0이 아닙니다."
                            : "TREE 레코드와 활성 패시브 트리 팩의 세대가 다릅니다." };
                    }
                    sawTree = true;
                } else if (!needsGenerationRecords && record.type == kRecordGear) {
                    std::span<const std::uint8_t> bytes = record.bytes;
                    GearHeader gear;
                    if (ReadGearHeader(record.version, bytes, gear) && gear.jewelCount != 0 &&
                        gear.jewelGeneration != expected) {
                        return { SaveDisposition::Preserve, "GEAR 소켓 주얼과 패시브 트리의 세대가 다릅니다." };
                    }
                } else if (!needsGenerationRecords && record.type == kRecordCore &&
                    record.version > kLegacyCoreVersion) {
                    return { SaveDisposition::Preserve, "세대 0 세이브에 세대 1 이상의 CORE 레코드가 있습니다." };
                } else if (!needsGenerationRecords && record.type == kRecordStarter) {
                    return { SaveDisposition::Preserve, "세대 0 세이브에 세대 1 이상의 STRT 레코드가 있습니다." };
                }
            }
            if ((!sawTree || !needsGenerationRecords || !choiceTree) &&
                std::ranges::find(batch.records, kRecordGrantedSkills, &RawSaveRecord::type) != batch.records.end()) {
                return { SaveDisposition::Preserve, "부여 스킬과 활성 패시브 트리의 판이 다릅니다." };
            }
            if (needsGenerationRecords && !sawTree) {
                return { SaveDisposition::Preserve, "세대 1 이상 세이브에 필수 TREE 레코드가 없습니다." };
            }
        }
        return decision;
    }

    bool WriteSnapshot(const Snapshot& snapshot, const SaveGeneration& generation, const RecordSink& sink,
        const Report& reportWarning, const Report& reportOmission)
    {
        const auto& [state, tracked, trackedItems, savedWorldDrops, savedMapState, savedSpeedMods, gen1Equipment] = snapshot;
        if (!AllowsRain(generation) &&
            (std::ranges::any_of(state.slots, [](const auto& slot) { return slot.occupied && ContainsRain(slot.gem); }) ||
             std::ranges::any_of(tracked, [](const auto& entry) { return ContainsRain(entry.gem); }))) {
            if (reportOmission) reportOmission("SaveLoad: incompatible development gem before record emission.");
            return false;
        }
        const bool choiceTree = UsesTreeChoices(generation.contentGeneration, generation.gameVersion);
        if (choiceTree ? !ValidChoiceRecord(state.tree) :
            (!state.tree.choiceSelections.empty() || !state.tree.enabledGrantedSkills.empty())) {
            if (reportOmission) reportOmission("SaveLoad: invalid TREE choices or incompatible tree version.");
            return false;
        }
        bool allWritten = true;
        std::size_t emittedBytes = 0;
        const auto emit = [&](RawSaveRecord&& record) {
            const auto bytes = record.bytes.size() + kSaveRecordHeaderBytes;
            if (record.bytes.size() > kMaxSaveRecordBytes || bytes > kMaxCosaveBytes - emittedBytes ||
                !sink(std::move(record))) {
                return false;
            }
            emittedBytes += bytes;
            return true;
        };
        const auto encode = [&](std::uint32_t type, std::uint32_t version, auto writePayload) {
            RecordBuffer buffer{ { type, version, {} } };
            if (writePayload(&buffer) && emit(std::move(buffer.record))) {
                return;
            }
            allWritten = false;
            if (reportWarning) {
                reportWarning(std::format("failed to write record 0x{:08X} v{}.", type, version));
            }
        };
        const auto coreVersion = generation.contentGeneration == 0 ? kLegacyCoreVersion : kCoreVersion;
        encode(kRecordCore, coreVersion, [&](RecordBuffer* intfc) {
            bool ok = intfc->WriteRecordData(&state.exileLevel, sizeof(state.exileLevel));
            ok = ok && intfc->WriteRecordData(&state.exileXp, sizeof(state.exileXp));
            ok = ok && intfc->WriteRecordData(&state.unallocatedPassivePoints, sizeof(state.unallocatedPassivePoints));
            ok = ok && WriteString(intfc, state.className);
            const std::uint8_t starterByte = state.starterGemsGiven ? 1 : 0;
            ok = ok && intfc->WriteRecordData(&starterByte, sizeof(starterByte));
            ok = ok && intfc->WriteRecordData(&state.nextGemInstanceId, sizeof(state.nextGemInstanceId));
            ok = ok && intfc->WriteRecordData(&state.appliedHealthDelta, sizeof(state.appliedHealthDelta));
            ok = ok && intfc->WriteRecordData(&state.appliedMagickaDelta, sizeof(state.appliedMagickaDelta));

            const auto slotCount = static_cast<std::uint32_t>(state.slots.size());
            ok = ok && intfc->WriteRecordData(&slotCount, sizeof(slotCount));
            for (const auto& slot : state.slots) {
                const std::uint8_t occupiedByte = slot.occupied ? 1 : 0;
                ok = ok && intfc->WriteRecordData(&occupiedByte, sizeof(occupiedByte));
                ok = ok && intfc->WriteRecordData(&slot.linkedAttackSlot, sizeof(slot.linkedAttackSlot));
                if (slot.occupied) {
                    ok = ok && WriteGemInstance(intfc, slot.gem, generation.contentGeneration, 0, true);
                }
            }
            if (coreVersion == kCoreVersion) {
                ok = ok && std::ranges::all_of(state.inputAssignments, IsValidInputSlotByte);
                ok = ok && intfc->WriteRecordData(state.inputAssignments.data(),
                    static_cast<std::uint32_t>(state.inputAssignments.size()));
            }
            return ok;
        });
        encode(kRecordPlayerRates, kPlayerRatesVersion, [&](RecordBuffer* intfc) {
            const PlayerRateDeltas deltas{ state.appliedSpeedMultDelta, state.appliedMagickaRateMultDelta };
            return AreValidPlayerRateDeltas(deltas) &&
                intfc->WriteRecordData(&deltas.speedMult, sizeof(deltas.speedMult)) &&
                intfc->WriteRecordData(&deltas.magickaRateMult, sizeof(deltas.magickaRateMult));
        });

        const auto gemKeysVersion = generation.contentGeneration == 0 ? kLegacyGemKeysVersion : kGemKeysV3Version;
        encode(kRecordGemKeys, gemKeysVersion, [&](RecordBuffer* intfc) {
            std::size_t candidateCount = tracked.size();
            // C-4, 재검수 R-3: 상한 초과 시 플레이어 소지품 → 바닥 → 그 밖 순으로 남긴다.
            const auto keep = [&] {
                if (generation.contentGeneration != 1) {
                    return SelectForSave(tracked, kMaxListLen);
                }
                // GKEY tracks forms already in the game save. CORE owns equipped gems and remains strict.
                std::vector<Core::SaveCapCandidate> candidates;
                std::vector<std::size_t> sourceIndices;
                candidates.reserve(tracked.size());
                sourceIndices.reserve(tracked.size());
                for (std::size_t i = 0; i < tracked.size(); ++i) {
                    const auto& entry = tracked[i];
                    if (!ContainsLegacyGemKey(entry.gem)) {
                        candidates.push_back({ entry.key.ownerFormId, entry.isWorld });
                        sourceIndices.push_back(i);
                    }
                }
                candidateCount = candidates.size();
                if (reportOmission && candidateCount < tracked.size()) {
                    reportOmission(std::format("GKEY omitted {} tracked gem entries containing legacy keys; physical forms remain.",
                        tracked.size() - candidateCount));
                }
                auto selected = Core::SelectEntriesWithinSaveCap(candidates, kMaxListLen, kPlayerRefFormId);
                for (auto& index : selected) {
                    index = sourceIndices[index];
                }
                return selected;
            }();
            if (reportWarning && keep.size() < candidateCount) {
                reportWarning(std::format("SaveLoad: GKEY count {} exceeded cap {}; dropped {} entries not held by the player first.",
                    candidateCount, kMaxListLen, candidateCount - keep.size()));
            }
            const auto trackedCount = static_cast<std::uint32_t>(keep.size());
            bool gkeyOk = intfc->WriteRecordData(&trackedCount, sizeof(trackedCount));
            for (std::size_t k = 0; k < keep.size() && gkeyOk; ++k) {
                const auto& entry = tracked[keep[k]];
                const std::uint8_t worldByte = entry.isWorld ? 1 : 0;
                gkeyOk = gkeyOk && intfc->WriteRecordData(&entry.key.ownerFormId, sizeof(entry.key.ownerFormId));
                gkeyOk = gkeyOk && intfc->WriteRecordData(&entry.key.uniqueId, sizeof(entry.key.uniqueId));
                gkeyOk = gkeyOk && intfc->WriteRecordData(&worldByte, sizeof(worldByte));
                gkeyOk = gkeyOk && WriteGemInstance(intfc, entry.gem, generation.contentGeneration);
                if (gemKeysVersion == kGemKeysV3Version) {
                    gkeyOk = gkeyOk && WriteGen1SaveName([intfc](const void* data, std::uint32_t size) {
                        return intfc->WriteRecordData(data, size);
                    }, entry.appliedName);
                }
            }
            return gkeyOk;
        });

        encode(kRecordTree, choiceTree ? kTreeChoiceVersion : kTreeVersion, [&](RecordBuffer* intfc) {
            const auto& tr = state.tree;
            if (tr.classSelected && tr.classContentId.empty() && reportWarning) {
                reportWarning("SaveLoad: selected class has no content ID; saving TREE with no class selected.");
            }
            const std::uint8_t selected = tr.classSelected && !tr.classContentId.empty() ? 1 : 0;
            const auto ascendancyId = tr.ascendancyId.empty() || tr.ascendancyId.starts_with("asc.")
                ? tr.ascendancyId : "asc." + tr.ascendancyId;
            bool treeOk = intfc->WriteRecordData(&tr.generation, sizeof(tr.generation));
            treeOk = treeOk && intfc->WriteRecordData(&kTreeClassSelectionMarker, sizeof(kTreeClassSelectionMarker));
            treeOk = treeOk && intfc->WriteRecordData(&selected, sizeof(selected));
            treeOk = treeOk && WriteString(intfc, selected ? tr.classContentId : std::string{});
            treeOk = treeOk && WriteString(intfc, ascendancyId);

            const auto nodeCount = static_cast<std::uint32_t>(std::min<std::size_t>(tr.allocatedNodes.size(), kMaxTreeNodes));
            treeOk = treeOk && intfc->WriteRecordData(&nodeCount, sizeof(nodeCount));
            for (std::uint32_t i = 0; i < nodeCount && treeOk; ++i) {
                treeOk = treeOk && intfc->WriteRecordData(&tr.allocatedNodes[i], sizeof(std::uint32_t));
            }

            const auto writeChoices = [&](const auto& choices, std::uint32_t cap) {
                std::vector<std::pair<std::uint32_t, std::uint32_t>> sorted(choices.begin(), choices.end());
                std::sort(sorted.begin(), sorted.end());
                const auto count = static_cast<std::uint32_t>(std::min<std::size_t>(sorted.size(), cap));
                if (!intfc->WriteRecordData(&count, sizeof(count))) return false;
                for (std::uint32_t i = 0; i < count; ++i) {
                    if (!intfc->WriteRecordData(&sorted[i].first, sizeof(std::uint32_t)) ||
                        !intfc->WriteRecordData(&sorted[i].second, sizeof(std::uint32_t))) return false;
                }
                return true;
            };
            treeOk = treeOk && writeChoices(tr.attributeSelections, kMaxTreeNodes);
            treeOk = treeOk && writeChoices(tr.masterySelections, kMaxListLen);

            treeOk = treeOk && intfc->WriteRecordData(&tr.bossKillCount, sizeof(tr.bossKillCount));
            treeOk = treeOk && intfc->WriteRecordData(&tr.dragonKillCount, sizeof(tr.dragonKillCount));
            treeOk = treeOk && intfc->WriteRecordData(&tr.ascendancyMilestonesBitmask, sizeof(tr.ascendancyMilestonesBitmask));
            if (choiceTree) treeOk = treeOk && writeChoices(tr.choiceSelections, kMaxTreeNodes);
            return treeOk;
        });

        if (choiceTree && !state.tree.enabledGrantedSkills.empty()) {
            encode(kRecordGrantedSkills, kGrantedSkillsVersion, [&](RecordBuffer* intfc) {
                const auto& enabled = state.tree.enabledGrantedSkills;
                std::vector<std::pair<std::uint32_t, std::uint32_t>> sorted(enabled.begin(), enabled.end());
                std::ranges::sort(sorted);
                const auto size = static_cast<std::uint32_t>(sorted.size());
                if (!intfc->WriteRecordData(&size, sizeof(size))) return false;
                for (const auto& [parent, effect] : sorted) {
                    if (!intfc->WriteRecordData(&parent, sizeof(parent)) || !intfc->WriteRecordData(&effect, sizeof(effect))) return false;
                }
                return true;
            });
        }

        const bool gen1 = generation.contentGeneration >= 1;
        encode(kRecordItems, gen1 ? kItemsV4Version : kItemsVersion, [&](RecordBuffer* intfc) {
            if (gen1) {
                return WriteGen1ItemsRecord(gen1Equipment.items, intfc->record.bytes);
            }
            const std::uint8_t starterCurrByte = state.starterCurrencyGiven ? 1 : 0;
            // C-4, 재검수 R-3: GKEY와 같은 순위로 남긴다(장비 칸 GEAR가 가리키는 플레이어 소지품이 빠지지 않게).
            const auto keep = SelectForSave(trackedItems, kMaxItemRecords);
            if (reportWarning && keep.size() < trackedItems.size()) {
                reportWarning(std::format("SaveLoad: ITEM count {} exceeded cap {}; dropped {} entries not held by the player first.",
                    trackedItems.size(), kMaxItemRecords, trackedItems.size() - keep.size()));
            }
            const auto itemCount = static_cast<std::uint32_t>(keep.size());
            bool itemOk = intfc->WriteRecordData(&starterCurrByte, sizeof(starterCurrByte));
            itemOk = itemOk && intfc->WriteRecordData(&itemCount, sizeof(itemCount));
            for (std::size_t k = 0; k < keep.size() && itemOk; ++k) {
                const auto& entry = trackedItems[keep[k]];
                const std::uint8_t worldByte = entry.isWorld ? 1 : 0;
                itemOk = itemOk && intfc->WriteRecordData(&entry.key.ownerFormId, sizeof(entry.key.ownerFormId));
                itemOk = itemOk && intfc->WriteRecordData(&entry.key.uniqueId, sizeof(entry.key.uniqueId));
                itemOk = itemOk && intfc->WriteRecordData(&worldByte, sizeof(worldByte));
                itemOk = itemOk && WritePoEItemRecordV2(intfc, entry.record);
            }
            return itemOk;
        });

        encode(kRecordWorldDrops, kWorldDropsVersion, [&](RecordBuffer* intfc) {
            const std::size_t startIdx = (savedWorldDrops.size() > kMaxWorldDropRecords)
                ? (savedWorldDrops.size() - kMaxWorldDropRecords) : 0;
            const auto wdrpCount = static_cast<std::uint32_t>(savedWorldDrops.size() - startIdx);
            bool wdrpOk = intfc->WriteRecordData(&wdrpCount, sizeof(wdrpCount));
            for (std::size_t i = startIdx; i < savedWorldDrops.size() && wdrpOk; ++i) {
                const auto& w = savedWorldDrops[i];
                wdrpOk = wdrpOk && intfc->WriteRecordData(&w.dropRefFormId, sizeof(w.dropRefFormId));
                wdrpOk = wdrpOk && intfc->WriteRecordData(&w.corpseRefFormId, sizeof(w.corpseRefFormId));
                wdrpOk = wdrpOk && intfc->WriteRecordData(&w.beamRefFormId, sizeof(w.beamRefFormId));
                wdrpOk = wdrpOk && intfc->WriteRecordData(&w.worldDropTier, sizeof(w.worldDropTier));
            }
            return wdrpOk;
        });

        encode(kRecordSpirit, kSpiritVersion, [&](RecordBuffer* intfc) {
            const std::uint8_t starterS5Byte = state.starterStage5GemsGiven ? 1 : 0;
            bool sprtOk = intfc->WriteRecordData(&state.activeAuraMask, sizeof(state.activeAuraMask));
            sprtOk = sprtOk && intfc->WriteRecordData(&starterS5Byte, sizeof(starterS5Byte));
            return sprtOk;
        });

        encode(kRecordGear, gen1 ? kGearV4Version : kGearVersion, [&](RecordBuffer* intfc) {
            if (gen1) {
                const auto& gear = gen1Equipment.gear;
                if (gear.treeGeneration == state.tree.generation) {
                    return WriteGen1GearRecord(gear, intfc->record.bytes);
                }
                if (!gear.jewels.empty()) {
                    return false;
                }
                auto emptySocketList = gear;
                emptySocketList.treeGeneration = state.tree.generation;
                return WriteGen1GearRecord(emptySocketList, intfc->record.bytes);
            }
            bool gearOk = intfc->WriteRecordData(&state.virtualRing2Key.ownerFormId, sizeof(state.virtualRing2Key.ownerFormId));
            gearOk = gearOk && intfc->WriteRecordData(&state.virtualRing2Key.uniqueId, sizeof(state.virtualRing2Key.uniqueId));
            gearOk = gearOk && intfc->WriteRecordData(&state.virtualRing2BaseFormId, sizeof(state.virtualRing2BaseFormId));
            gearOk = gearOk && intfc->WriteRecordData(&state.virtualBeltKey.ownerFormId, sizeof(state.virtualBeltKey.ownerFormId));
            gearOk = gearOk && intfc->WriteRecordData(&state.virtualBeltKey.uniqueId, sizeof(state.virtualBeltKey.uniqueId));
            gearOk = gearOk && intfc->WriteRecordData(&state.virtualBeltBaseFormId, sizeof(state.virtualBeltBaseFormId));

            const auto charmCount = static_cast<std::uint32_t>(state.charmSlots.size());
            gearOk = gearOk && intfc->WriteRecordData(&charmCount, sizeof(charmCount));
            for (std::uint32_t c = 0; c < charmCount && gearOk; ++c) {
                const auto& cs = state.charmSlots[c];
                const std::uint8_t occ = cs.occupied ? 1 : 0;
                const auto kindByte = static_cast<std::uint8_t>(cs.kind);
                gearOk = gearOk && intfc->WriteRecordData(&occ, sizeof(occ));
                gearOk = gearOk && intfc->WriteRecordData(&kindByte, sizeof(kindByte));
                gearOk = gearOk && intfc->WriteRecordData(&cs.charges, sizeof(cs.charges));
            }

            std::vector<std::pair<std::uint32_t, Core::PoEItemRecord>> sortedJewels(
                state.socketedJewels.begin(), state.socketedJewels.end());
            std::sort(sortedJewels.begin(), sortedJewels.end(),
                [](const auto& a, const auto& b) { return a.first < b.first; });
            if (reportWarning && sortedJewels.size() > kMaxSocketedJewels) {
                reportWarning(std::format("SaveLoad: socketed jewel count {} exceeded cap {}.", sortedJewels.size(), kMaxSocketedJewels));
            }
            const auto jewelCount = static_cast<std::uint32_t>(std::min<std::size_t>(sortedJewels.size(), kMaxSocketedJewels));
            gearOk = gearOk && intfc->WriteRecordData(&jewelCount, sizeof(jewelCount));
            const auto jewelGeneration = state.tree.generation;
            gearOk = gearOk && intfc->WriteRecordData(&jewelGeneration, sizeof(jewelGeneration));
            for (std::uint32_t j = 0; j < jewelCount && gearOk; ++j) {
                gearOk = gearOk && intfc->WriteRecordData(&sortedJewels[j].first, sizeof(std::uint32_t));
                gearOk = gearOk && WritePoEItemRecordV2(intfc, sortedJewels[j].second);
            }
            return gearOk;
        });

        if (!savedSpeedMods.empty()) {
            encode(kRecordSpeedMods, kSpeedModsVersion, [&](RecordBuffer* intfc) {
                const auto spdmCount = static_cast<std::uint32_t>(std::min<std::size_t>(savedSpeedMods.size(), kMaxListLen));
                if (reportWarning && savedSpeedMods.size() > kMaxListLen) {
                    // Codex 지적 13: 상한을 넘은 액터의 원복 근거는 이 세이브에 남지 않는다. 조용히 버리지 않고 알린다.
                    reportWarning(std::format("SaveLoad: SPDM has {} actors over cap {}; {} SpeedMult revert(s) will not be saved.",
                        savedSpeedMods.size(), kMaxListLen, savedSpeedMods.size() - kMaxListLen));
                }
                bool spdmOk = intfc->WriteRecordData(&spdmCount, sizeof(spdmCount));
                for (std::uint32_t i = 0; i < spdmCount && spdmOk; ++i) {
                    spdmOk = spdmOk && intfc->WriteRecordData(&savedSpeedMods[i].first, sizeof(std::uint32_t));
                    spdmOk = spdmOk && intfc->WriteRecordData(&savedSpeedMods[i].second, sizeof(float));
                }
                return spdmOk;
            });
        }

        // ATLS and MAPS are independent records. An inactive MAPS payload contains only active=0.
        const auto atlasVersion = AtlasVersionForGeneration(generation.contentGeneration);
        const auto mapsVersion = MapVersionForGeneration(generation.contentGeneration);
        encode(kRecordAtlas, atlasVersion, [&](RecordBuffer* intfc) {
            return WriteAtlasSave([&](const void* data, std::uint32_t size) {
                return intfc->WriteRecordData(data, size);
            }, state.atlas, atlasVersion);
        });
        encode(kRecordMaps, mapsVersion, [&](RecordBuffer* intfc) {
            return WriteMapRunSave([&](const void* data, std::uint32_t size) {
                return intfc->WriteRecordData(data, size);
            }, savedMapState, mapsVersion);
        });

        // 기존 지급 목록은 구판 그대로, 새 게임과 미수령·선택 이력은 v2로 쓴다.
        if (generation.contentGeneration != 0) {
            const bool choices = state.starterGrantedIds.empty() || !state.starterInstances.empty();
            encode(kRecordStarter, choices ? kStarterChoiceVersion : kStarterVersion, [&](RecordBuffer* intfc) {
                if (state.starterGrantedIds.size() > kMaxStarterGrantedIds || !ValidStarterSequence(state)) {
                    return false;
                }
                const auto count = static_cast<std::uint32_t>(state.starterGrantedIds.size());
                if (!intfc->WriteRecordData(&count, sizeof(count))) {
                    return false;
                }
                std::unordered_set<std::string_view> seen;
                seen.reserve(state.starterGrantedIds.size());
                for (std::size_t i = 0; i < state.starterGrantedIds.size(); ++i) {
                    const auto& id = state.starterGrantedIds[i];
                    if (!IsValidStarterContentId(id) || !seen.insert(id).second || !WriteString(intfc, id)) {
                        return false;
                    }
                    if (choices) {
                        const auto key = state.starterInstances[i];
                        if (!intfc->WriteRecordData(&key, sizeof(key))) return false;
                    }
                }
                return true;
            });
        }

        if (allWritten) {
            allWritten = emit({ kRecordGeneration, kGenerationRecordVersion, WriteGenerationRecord(generation) });
        }
        return allWritten;
    }
}
