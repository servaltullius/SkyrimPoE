        // ST12 (SkyUI tooltip plan, ST12 and 3.4): with the patched Grid Inventory host loaded, the tooltip must never
        // show over a screen Grid takes, including the moment Grid hides the vanilla menu it intercepts, and must
        // still show in a vanilla menu Grid leaves alone. Grid 1.6.7 takes InventoryMenu, every ContainerMenu mode and
        // BarterMenu (main.cpp HandleInventoryMenuIntercept, HandleContainerMenuIntercept, HandleBarterMenuIntercept)
        // and leaves GiftMenu to the engine, so each of those is opened here and the tooltip is watched every frame.
        //
        // Grid's screens alone never put a vanilla item menu in front of the tooltip, so they cannot show whether the
        // tooltip honours GridProvider::ScreenOpen(). Overlay does: Grid keeps its session open under a gift menu
        // (it closes only for the journal, map and stats menus, HandleMenuHopClose), so the gift menu is opened over
        // the Grid inventory and the dagger selected there. Gift, just before it, is the same selection without Grid
        // and must show the tooltip; Overlay must not.
        enum class TooltipGridCase { Inventory, Chest, Companion, Barter, Gift, Overlay };
        constexpr std::array kTooltipGridCases{ TooltipGridCase::Inventory, TooltipGridCase::Chest,
            TooltipGridCase::Companion, TooltipGridCase::Barter, TooltipGridCase::Gift, TooltipGridCase::Overlay };
        constexpr std::string_view kGridMenuName = "GridInventoryMenu";
        constexpr std::uint64_t kTooltipGridHoldFrames = 60;    // keep a screen Grid took open this long
        constexpr std::uint64_t kTooltipGridSettleFrames = 30;  // and keep watching this long after it closes
        constexpr auto kTooltipGridOverlayWait = std::chrono::seconds(2);  // many tooltip refreshes after the select
        constexpr auto kTooltipGridStepLimit = std::chrono::seconds(15);

        struct TooltipGridScene
        {
            enum class Step { Travel, Prepare, Gather, Open, Watch, Close, Settle };
            Step step = Step::Travel;
            Clock::time_point since;
            std::uint64_t frame = 0;
            std::size_t index = 0;
            NamesTradePiece piece;
            RE::ObjectRefHandle chest;
            std::optional<std::uint32_t> startControls;
            std::uint64_t gridFrame = 0;  // first frame of this case with the Grid screen up
            unsigned vanillaFrames = 0, gridFrames = 0, screenFrames = 0, shownFrames = 0;
            Clock::time_point selectedAt;  // last select request
            Clock::time_point selectedTime;  // Overlay: when the dagger row became the selection
            bool tooltipSeen = false;
            bool giftRequested = false;
        } g_tooltipGrid;

        const char* TooltipGridCaseName(TooltipGridCase kind)
        {
            switch (kind) {
            case TooltipGridCase::Inventory: return "inventory";
            case TooltipGridCase::Chest: return "chest";
            case TooltipGridCase::Companion: return "companion";
            case TooltipGridCase::Barter: return "barter";
            case TooltipGridCase::Gift: return "gift";
            default: return "overlay";
            }
        }

        std::string_view TooltipGridVanillaMenu(TooltipGridCase kind)
        {
            switch (kind) {
            case TooltipGridCase::Inventory: return RE::InventoryMenu::MENU_NAME;
            case TooltipGridCase::Chest:
            case TooltipGridCase::Companion: return RE::ContainerMenu::MENU_NAME;
            case TooltipGridCase::Barter: return RE::BarterMenu::MENU_NAME;
            default: return RE::GiftMenu::MENU_NAME;  // Gift and Overlay
            }
        }

        void TooltipGridStep(TooltipGridScene::Step step)
        {
            g_tooltipGrid.step = step;
            g_tooltipGrid.since = Clock::now();
            g_tooltipGrid.frame = MainUpdateHook::EngineFrameCount();
        }

        // kForceHide is also how Grid closes its own screen (UIRoot::Close), and GridInventoryMenu::OnHide runs the full
        // session close (CloseSession) on it; kHide would only suppress the Grid screen, not close it.
        void HideTooltipGridMenu(std::string_view name)
        {
            if (auto* queue = RE::UIMessageQueue::GetSingleton())
                queue->AddMessage(RE::BSFixedString(name), RE::UI_MESSAGE_TYPE::kForceHide, nullptr);
        }

        void FinishTooltipGrid(const std::string& reason)
        {
            const auto& scene = g_tooltipGrid;
            if (!g_namesSave.passed)
                LogInfo(std::format("tooltip-grid 실패 단계 {} / 경우 {}: {}", static_cast<unsigned>(scene.step),
                    scene.index < kTooltipGridCases.size() ? TooltipGridCaseName(kTooltipGridCases[scene.index]) : "-", reason));
            HideTooltipGridMenu(kGridMenuName);
            HideTooltipGridMenu(RE::GiftMenu::MENU_NAME);
            CloseTooltipMenus(true);
            if (scene.startControls) RestoreNamesControls(*scene.startControls);
        }

        bool OpenTooltipGridCase(TooltipGridCase kind, RE::Actor& vendor, RE::Actor& follower, RE::TESObjectREFR& chest)
        {
            switch (kind) {
            case TooltipGridCase::Inventory:
            case TooltipGridCase::Overlay:  // the gift menu goes over it once Grid has taken the inventory
                if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                    queue->AddMessage(RE::InventoryMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kShow, nullptr);
                    return true;
                }
                return false;
            case TooltipGridCase::Chest: RE::ContainerMenu::OpenMenu(&chest, RE::ContainerMenu::ContainerMode::kLoot); return true;
            case TooltipGridCase::Companion: RE::ContainerMenu::OpenMenu(&follower, RE::ContainerMenu::ContainerMode::kNPCMode); return true;
            case TooltipGridCase::Barter: RE::BarterMenu::OpenMenu(&vendor); return true;
            default: RE::GiftMenu::OpenMenuAsGifter(&follower); return true;
            }
        }

        // Selects the dagger's row in the open gift menu; true once it is the selection.
        bool TooltipGridDaggerSelected()
        {
            auto& scene = g_tooltipGrid;
            const auto sample = Tip::Capture(Tip::Menu::Gift, true);
            if (!sample.ready || sample.modal) return false;
            const auto row = NamesProbeRow(sample, scene.piece.item);
            if (!row) return false;
            if (sample.selected && sample.data.at("selectedIndex") == *row) return true;
            if (Clock::now() - scene.selectedAt >= std::chrono::milliseconds(400)) {
                scene.selectedAt = Clock::now();
                (void)Tip::Select(Tip::Menu::Gift, *row);
            }
            return false;
        }

        // The gift menu is left to the engine, so selecting the dagger there must raise our tooltip for it.
        bool TooltipGridGiftShown(RE::PlayerCharacter& player)
        {
            auto& scene = g_tooltipGrid;
            if (!TooltipGridDaggerSelected()) return false;
            const auto applied = SkyUiTooltip::Applied();
            if (!SkyUiTooltip::Shown() || !applied.is_object() || applied.at("holder") != player.GetFormID() ||
                applied.at("form") != scene.piece.item.base->GetFormID()) return false;
            const auto& text = applied.at("text").get_ref<const std::string&>();
            return text.starts_with(scene.piece.item.name + "\n");
        }

        void TickTooltipGrid(RE::PlayerCharacter& player, RE::UI& ui)
        {
            auto& scene = g_tooltipGrid;
            using enum TooltipGridScene::Step;
            if (scene.since != Clock::time_point{} && Clock::now() - scene.since > kTooltipGridStepLimit) {
                FinishAndScheduleQuit(std::format("Grid 공존 시험 단계 {} / 경우 {} 시간 초과(Grid 화면 {}프레임, 바닐라 {}프레임).",
                    static_cast<unsigned>(scene.step),
                    scene.index < kTooltipGridCases.size() ? TooltipGridCaseName(kTooltipGridCases[scene.index]) : "-",
                    scene.gridFrames, scene.vanillaFrames));
                return;
            }
            auto* vendor = RE::TESForm::LookupByID<RE::Actor>(kNamesMerchant);
            auto* follower = RE::TESForm::LookupByID<RE::Actor>(kNamesFollower);
            if (!vendor || vendor->IsDisabled() || vendor->IsDead() || !follower || follower->IsDisabled() || follower->IsDead()) {
                FinishAndScheduleQuit("기준 세이브에서 벨레쏘어 또는 리디아를 확인하지 못했습니다.");
                return;
            }
            if (scene.step == Travel) {
                if (!NamesNormalLoad() || !vendor->GetParentCell()) {
                    FinishAndScheduleQuit("Grid 공존 준비: 기준 세이브 또는 상인 셀 불일치.");
                    return;
                }
                if (!GridProvider::HostDetected()) {
                    FinishAndScheduleQuit("Grid Inventory 호스트가 감지되지 않았습니다(Grid 시험 프로필이 아님).");
                    return;
                }
                scene.startControls = NamesPlayerControls();
                SkyUiTooltip::ObservePage();
                player.MoveTo(vendor);
                TooltipGridStep(Prepare);
                return;
            }
            if (scene.step == Prepare) {
                if (player.GetParentCell() != vendor->GetParentCell() || !vendor->Is3DLoaded() || !IsPlayerReadyInWorld()) return;
                auto* dagger = RE::TESForm::LookupByID<RE::TESObjectWEAP>(kSteelDaggerId);
                auto* chestBase = RE::TESForm::LookupByID<RE::TESObjectCONT>(kProbeChestBase);
                if (!dagger || !chestBase || !NamesTradeGear(player, scene.piece, dagger, Core::Gen1Rarity::Magic, 430, true)) {
                    FinishAndScheduleQuit("Grid 공존 시험용 개명 매직 단검 준비 실패.");
                    return;
                }
                const auto chest = player.PlaceObjectAtMe(chestBase, false);
                if (!chest) {
                    FinishAndScheduleQuit("Grid 공존 시험용 상자 생성 실패.");
                    return;
                }
                auto position = player.GetPosition();
                position.x += 96.0f * std::sin(player.GetAngleZ());
                position.y += 96.0f * std::cos(player.GetAngleZ());
                chest->SetPosition(position);
                scene.chest = chest->CreateRefHandle();
                follower->MoveTo(&player);
                TooltipGridStep(Gather);
                return;
            }
            const auto chest = scene.chest.get();
            if (!chest) {
                FinishAndScheduleQuit("Grid 공존 시험용 상자 참조 누락.");
                return;
            }
            if (scene.step == Gather) {
                if (!NamesNpcNear(player, *follower)) follower->MoveTo(&player);
                if (NamesNpcNear(player, *follower) && follower->Is3DLoaded() && chest->Is3DLoaded()) TooltipGridStep(Open);
                return;
            }
            if (scene.index == kTooltipGridCases.size()) {
                if (scene.startControls) RestoreNamesControls(*scene.startControls);
                CompleteNamesExtra();
                return;
            }
            const auto kind = kTooltipGridCases[scene.index];
            const bool gift = kind == TooltipGridCase::Gift;
            const bool vanillaOpen = ui.IsMenuOpen(TooltipGridVanillaMenu(kind));
            const bool gridOpen = ui.IsMenuOpen(kGridMenuName);
            const auto frame = MainUpdateHook::EngineFrameCount();
            if (scene.step != Open) {
                scene.vanillaFrames += vanillaOpen ? 1u : 0u;
                scene.gridFrames += gridOpen ? 1u : 0u;
                scene.screenFrames += GridProvider::ScreenOpen() ? 1u : 0u;
                scene.shownFrames += SkyUiTooltip::Shown() ? 1u : 0u;
                if (gridOpen && !scene.gridFrame) scene.gridFrame = frame;
            }
            switch (scene.step) {
            case Open:
                // Opening BarterMenu outside dialogue turns kMainFour off; give it back between cases.
                if (scene.startControls) RestoreNamesControls(*scene.startControls);
                if (!NamesNpcNear(player, *follower)) follower->MoveTo(&player);
                scene.vanillaFrames = scene.gridFrames = scene.screenFrames = scene.shownFrames = 0;
                scene.gridFrame = 0;
                scene.tooltipSeen = scene.giftRequested = false;
                scene.selectedAt = scene.selectedTime = {};
                if (!OpenTooltipGridCase(kind, *vendor, *follower, *chest)) {
                    FinishAndScheduleQuit(std::format("{} 메뉴 열기 요청 실패.", TooltipGridCaseName(kind)));
                    return;
                }
                TooltipGridStep(Watch);
                break;
            case Watch:
                if (kind == TooltipGridCase::Overlay) {
                    if (!scene.gridFrame || frame < scene.gridFrame + kTooltipGridHoldFrames) return;
                    if (!scene.giftRequested) {
                        RE::GiftMenu::OpenMenuAsGifter(follower);
                        scene.giftRequested = true;
                        return;
                    }
                    if (!gridOpen) {
                        FinishAndScheduleQuit("선물 메뉴를 여는 사이 Grid 화면이 닫혔습니다(겹친 상태를 만들지 못함).");
                        return;
                    }
                    if (!vanillaOpen) return;
                    if (scene.selectedTime == Clock::time_point{}) {
                        if (TooltipGridDaggerSelected()) scene.selectedTime = Clock::now();
                        return;
                    }
                    if (Clock::now() - scene.selectedTime < kTooltipGridOverlayWait) return;
                    HideTooltipGridMenu(RE::GiftMenu::MENU_NAME);
                    HideTooltipGridMenu(kGridMenuName);
                    TooltipGridStep(Close);
                    return;
                }
                if (gift) {
                    if (gridOpen) {
                        FinishAndScheduleQuit("Grid가 선물 메뉴를 가져갔습니다(이 시험의 전제와 다름).");
                        return;
                    }
                    if (!vanillaOpen || !TooltipGridGiftShown(player)) return;
                    scene.tooltipSeen = true;
                    HideTooltipGridMenu(RE::GiftMenu::MENU_NAME);
                    TooltipGridStep(Close);
                    return;
                }
                if (!scene.gridFrame || frame < scene.gridFrame + kTooltipGridHoldFrames || vanillaOpen) return;
                HideTooltipGridMenu(kGridMenuName);
                TooltipGridStep(Close);
                break;
            case Close:
                if (gridOpen || vanillaOpen || ui.IsMenuOpen(RE::TweenMenu::MENU_NAME)) return;
                TooltipGridStep(Settle);
                break;
            case Settle: {
                if (frame < scene.frame + kTooltipGridSettleFrames) return;
                const bool overlay = kind == TooltipGridCase::Overlay;
                const bool gridHeld = scene.gridFrames > 0 && scene.screenFrames > 0 && scene.shownFrames == 0;
                const bool ok = gift ? scene.tooltipSeen && scene.gridFrames == 0 :
                    overlay ? gridHeld && scene.vanillaFrames > 0 && scene.selectedTime != Clock::time_point{} : gridHeld;
                NamesObserve("tooltip grid case", { { "case", TooltipGridCaseName(kind) }, { "ok", ok },
                    { "vanillaFrames", scene.vanillaFrames }, { "gridFrames", scene.gridFrames },
                    { "screenOpenFrames", scene.screenFrames }, { "tooltipShownFrames", scene.shownFrames },
                    { "tooltipSeen", scene.tooltipSeen }, { "daggerSelected", scene.selectedTime != Clock::time_point{} } });
                if (!ok) {
                    FinishAndScheduleQuit(gift ? std::string("Grid가 넘긴 선물 메뉴에서 툴팁이 뜨지 않았습니다.") :
                        overlay ? std::format("Grid 화면 위 선물 메뉴에서 단검을 고른 뒤 툴팁이 {}프레임 보였거나 겹친 상태를 확인하지 못했습니다.",
                                      scene.shownFrames) :
                        std::format("Grid가 맡은 {} 화면에서 툴팁이 {}프레임 보였거나 Grid 화면을 확인하지 못했습니다.",
                            TooltipGridCaseName(kind), scene.shownFrames));
                    return;
                }
                ++scene.index;
                TooltipGridStep(Open);
                break;
            }
            default: break;
            }
        }
