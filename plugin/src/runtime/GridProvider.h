#pragma once
#include "core/GridInventory.h"
#include <span>

namespace SkyrimPoE::Core { class Gen1ItemPack; class StatEngine; class DataPack; struct StatSnapshot; }
namespace SkyrimPoE::Runtime { struct CraftActionResult; }
namespace SkyrimPoE::Runtime::GridProvider
{
    void Listen(const SKSE::MessagingInterface* messaging);
    void Initialize(const Core::Gen1ItemPack* items, const Core::DataPack* gems, Core::StatEngine* stats,
        bool enabled, bool drops, std::uint32_t gearKey);
    void InventoryChanged(std::uint32_t oldOwner, std::uint32_t newOwner) noexcept;
    void Invalidate() noexcept;
    void WorldReady() noexcept;
    void ResetWorld() noexcept;
    void Tick();
    bool ScreenOpen();
    // A Grid Inventory host announced itself and its services passed the ABI check.
    bool HostDetected();
    bool UsesEngineRings() noexcept;
    std::string_view IdentifyJewelDisabledReason(RE::PlayerCharacter* player, RE::FormID formId);
    // All source IDs come from positive-count player inventory rows in the same scan.
    std::vector<std::vector<std::string_view>> PreviewGearCurrencies(RE::PlayerCharacter* player,
        std::span<const GridInvAPI::ItemKey> targets, std::span<const std::string_view> sourceIds);

    // An isolated host session for AutoTest uses the same callbacks and game-thread transaction pump.
    class Session
    {
    public:
        explicit Session(bool drops = false) : drops_(drops) {}
        void SetDropsEnabled(bool drops) { drops_ = drops; }
        GridInvAPI::Provider Provider();
        void Update(const GridInvAPI::HostServices& host, bool dirty, CraftActionResult* executed = nullptr);
    private:
        Core::Grid::Snapshots snapshots_;
        Core::Grid::DropQueue queue_;
        std::shared_ptr<const Core::StatSnapshot> publishedStat_;
        std::uint64_t revision_{}, world_{};
        std::uint32_t partner_{}, kind_{};
        bool ready_{}, open_{}, drops_{};
    };
}
