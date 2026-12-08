        // The test driver and tooltip both read the engine, but only this driver picks rows.
        // All assertions about rendering use the page acknowledgement captured by the runtime.
        void TickTooltipCards(RE::PlayerCharacter* player, RE::UI* ui, Tip::Menu menu, double elapsed, std::uint64_t frame)
        {
            using enum CardStep;
            auto& scene = g_tooltip;
            auto step = [&](CardStep next) {
                scene.cardStep = next;
                NextTooltip(TooltipStep::List);
            };
            auto fail = [&](std::string reason) {
                scene.testFailure = std::move(reason);
                step(Rollback);
            };
            auto record = [&](std::string_view stage, const nlohmann::json& evidence) {
                Tip::Record({{"kind","tooltipCheck"},{"stage",stage},{"case",scene.cardIndex},{"evidence",evidence}});
            };
            auto* queue = RE::UIMessageQueue::GetSingleton();
            if (!queue) { fail("UI 메시지 대기열 없음"); return; }
            const auto close = [&](std::string_view name) {
                queue->AddMessage(RE::BSFixedString(name),RE::UI_MESSAGE_TYPE::kForceHide,nullptr);
            };
            constexpr std::array blockers{RE::Console::MENU_NAME,RE::MessageBoxMenu::MENU_NAME,RE::BookMenu::MENU_NAME};
            if (scene.cardStep == Rollback) {
                for (const auto name : blockers) if (ui->IsMenuOpen(name)) { close(name); return; }
                if (!AbortTooltipProbe(scene.testFailure)) return;
                g_tooltipAbortReason.reset();
                g_tooltipProbeReported = true;
                const bool ok = scene.testFailure.empty() && scene.rollbackClean;
                g_session.completedNormally = ok;
                Check("SkyUI_Tooltip",ok,ok ? "페이지 적용·차단·수명·빈 목록과 시험물 원복 확인" : scene.testFailure);
                FinishAndScheduleQuit("SkyUI 툴팁 시험 종료");
                return;
            }
            const auto& test = scene.cards.at(scene.cardIndex);
            auto select = [&](const CardCase& target) {
                auto sample = Tip::Capture(menu,true);
                if (!sample.ready) return false;
                if (target.gem && target.tracked == 1 && target.owner == player->GetFormID()) {
                    const auto first = Tip::FindRow(sample, scene.tracked[3].key, target.form);
                    const auto second = Tip::FindRow(sample, scene.tracked[4].key, target.form);
                    const auto differentLevel = Tip::FindRow(sample, scene.tracked[7].key, target.form);
                    if (!first || !second || !differentLevel) return false;
                    // Real AE 1.6.1170 + SkyUI splits distinct ExtraTextDisplayData instances onto separate rows
                    // even when two Lv.2 gems share the exact same display name.
                    if (first == second || first == differentLevel || second == differentLevel) {
                        record("젬 레벨별 줄", { {"Lv.2 (2소켓)", *first}, {"Lv.2 (3소켓)", *second},
                            {"Lv.1", *differentLevel} });
                        fail("개명된 스킬 젬 줄 분할 불일치");
                        return false;
                    }
                    record("젬 레벨별 줄", { {"Lv.2 (2소켓)", *first}, {"Lv.2 (3소켓)", *second},
                        {"Lv.1", *differentLevel} });
                    if (!Tip::Select(menu, *first)) return false;
                    scene.expectedIndex = *first;
                    return true;
                }
                const auto& rows = sample.data.at("rows");
                for (const auto& row : rows) {
                    if (!row.contains("form") || row["form"] != target.form || row["owner"]["form"] != target.owner) continue;
                    if (target.tracked && !std::ranges::any_of(row["extras"],[](const auto& extra) {
                        return extra.contains("ledger") && (!extra.at("ledger").at("itemTracker").is_null() ||
                            !extra.at("ledger").at("gemInventory").is_null());
                    })) continue;
                    const int index = row["index"];
                    if (Tip::Select(menu,index)) { scene.expectedIndex = index; return true; }
                }
                return false;
            };
            auto openInventory = [&] { queue->AddMessage(RE::InventoryMenu::MENU_NAME,RE::UI_MESSAGE_TYPE::kShow,nullptr); };
            // 열린 상자 메뉴에 물건을 넣고 뺀 뒤에는 SendInventoryUpdateMessage만으로 SkyUI 목록이 다시 그려지지 않는다(2026-12-07 실측).
            // 엔진이 인벤토리 변경 때 쓰는 목록 갱신으로 줄을 다시 만든다.
            auto refreshContainerList = [&](RE::TESObjectREFR* owner) {
                const auto menuPtr = ui->GetMenu<RE::ContainerMenu>();
                auto* list = menuPtr ? menuPtr->GetRuntimeData().itemList : nullptr;
                if (list && owner) list->Update(owner);
            };
            switch (scene.cardStep) {
            case Select: {
                if (!ui->IsMenuOpen(Tip::MenuName(menu))) {
                    if (frame <= scene.startedFrame+1 || elapsed < 0.2) break;
                    if (!scene.side) openInventory();
                    else if (auto chest = scene.chest.get()) RE::ContainerMenu::OpenMenu(chest.get(),RE::ContainerMenu::ContainerMode::kLoot);
                    break;
                }
                if (scene.side == 1 && test.owner == player->GetFormID()) {
                    if (!Tip::ChangeList(menu,Tip::ListAction::SwitchSide)) { fail("상자에서 플레이어 목록 열기 실패"); break; }
                    scene.side = 2;
                }
                if (select(test)) step(Observe);
                break;
            }
            case Observe: {
                if (frame <= scene.startedFrame || elapsed < 0.15) break;
                const auto sample = Tip::Capture(menu,false);
                if (!sample.selected || sample.data["selectedIndex"] != scene.expectedIndex) break;
                const auto seen = SkyUiTooltip::Applied();
                if (test.misc) {
                    if (SkyUiTooltip::Shown() || !seen.is_null()) break;
                    record("일반 잡화 숨김",sample.data["row"]["name"]);
                } else {
                    if (!seen.is_object() || seen["row"] != scene.expectedIndex || seen["form"] != test.form ||
                        seen["owner"] != test.owner || seen["visible"] != true || seen["id"]["measure"] == 0) break;
                    if (scene.rerolled && scene.side == 1 && !test.gem && seen["id"]["content"] == scene.previousRequest) break;
                    const auto text = seen["text"].get<std::string>();
                    const auto& entryName = sample.data.at("selectedEntry").at("text");
                    const auto name = entryName.is_string() ? entryName.get<std::string>() :
                        sample.data.at("row").at("name").get<std::string>();
                    bool correct = text.substr(0,text.find('\n')) == name;
                    const bool owned = test.owner == player->GetFormID();
                    const bool multiple = test.tracked > 1 || (test.tracked && test.plain);
                    const auto footer = std::string_view(text).substr(text.rfind('\n') + 1);
                    const bool linesOmitted = footer.starts_with("…외 ");
                    if (test.form != scene.currency && !linesOmitted) {
                        correct &= footer == Core::SkyTooltip::Footer(owned,test.gem,multiple,SkyUiTooltip::GearKey());
                    }
                    for (unsigned i=0;i<4;++i)
                        correct &= std::abs(seen["rect"][i].get<double>() - seen["expectedRect"][i].get<double>()) <= 1.5;
                    if (test.gem && !test.tracked) {
                        const auto* def = g_dataPack ? g_dataPack->FindGem(std::string(kProbeSupport),1) : nullptr;
                        const auto description = def ? Core::BuildGemHelpText(*def,1) : std::string{};
                        correct &= !description.empty() &&
                            text.starts_with(name + "\n보조 젬\n젬 레벨 1\n" + description + "\n");
                    } else if (test.gem) {
                        correct &= text.contains("젬 레벨") && text.contains("보조 소켓");
                        const auto* def = g_dataPack ? g_dataPack->FindGem(std::string(kProbeSpark), 1) : nullptr;
                        const std::uint8_t level = owned ? 2 : 3;
                        const auto description = def ? Core::BuildGemHelpText(*def, level) : std::string{};
                        correct &= text.starts_with(std::format("{}\n스킬 젬 · 주문\n젬 레벨 {}\n보조 소켓 2칸\n", name, level)) &&
                            !description.empty() && text.contains("\n" + description);
                    } else if (test.tracked) {
                        unsigned examples = 0;
                        constexpr std::string_view heading = "\n[매직] ";
                        auto cursor = text.find(heading);
                        for (const auto& extra : sample.data.at("row").at("extras")) {
                            if (examples >= 5) break;
                            const Core::InventoryItemKey key{test.owner,extra.at("uid").get<std::uint16_t>()};
                            if (!std::ranges::any_of(scene.tracked,[&](const auto& fixture) {
                                return fixture.form == test.form && fixture.key == key;
                            })) continue;
                            const auto item = ItemTracker::FindGen1ByKey(key,test.form);
                            if (!item) { correct = false; break; }
                            const auto payload = Core::BuildGen1EquipmentPayload(*EquipmentSync::Gen1Items(),*item);
                            if (!payload) { correct = false; break; }
                            std::string_view section = text;
                            if (test.tracked > 1 || test.plain) {
                                if (cursor == text.npos) { correct = false; break; }
                                const auto start = cursor + heading.size();
                                cursor = text.find(heading,start);
                                section = section.substr(start,cursor == text.npos ? text.npos : cursor-start);
                            }
                            bool optionFound = false;
                            for (const auto& affix : (*payload)["affixes"]) {
                                auto option = affix.value("textKo",std::string{});
                                if (option.empty()) option = affix.value("text",std::string{});
                                optionFound |= !option.empty() && section.contains(option);
                            }
                            correct &= optionFound;
                            ++examples;
                        }
                        correct &= examples == std::min(test.tracked,5u);
                        if (test.tracked > 1) {
                            correct &= cursor == text.npos;
                        }
                        if (test.plain) correct &= text.contains(std::format("옵션 없음 {}개",test.plain));
                        correct &= text.contains("+1개") == (test.tracked == 6);
                    } else if (test.form == scene.currency) {
                        correct &= text.contains("감정") && !text.contains("옵션 없음");
                    } else correct &= text.contains("PoE 옵션 없음");
                    record("페이지 적용",seen);
                    if (!correct) { fail("선택한 시험물의 문장 또는 최종 사각형 불일치"); break; }
                    if (scene.side == 1 && !test.gem && test.tracked == 1) {
                        const auto& fixture = scene.tracked[5];
                        if (!scene.rerolled) {
                            const auto old = ItemTracker::FindGen1ByKey(fixture.key,fixture.form);
                            if (!old) { fail("다시 굴릴 장비 없음"); break; }
                            auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(fixture.form);
                            const auto category = EquipmentSync::ClassifyGen1Equipment(object);
                            if (!category) { fail("다시 굴릴 장비 분류 없음"); break; }
                            std::mt19937_64 random(435);
                            const auto next = Core::IdentifyGen1Item(*EquipmentSync::Gen1Items(), category->family,
                                category->defence, old->itemLevel, Core::Gen1Rarity::Magic,random);
                            if (!next || next->affixes.empty() || next->affixes == old->affixes ||
                                !ItemTracker::UpsertGen1(fixture.key,fixture.form,*next)) {
                                fail("같은 줄의 새 옵션 준비 실패");
                                break;
                            }
                            scene.rerolled = true;
                            scene.previousRequest = seen["id"]["content"];
                            scene.lastCard = seen;
                            step(Observe);
                            break;
                        }
                        if (seen["id"]["content"] == scene.previousRequest || seen["text"] == scene.lastCard["text"]) break;
                    }
                    scene.lastCard = seen;
                    if (!scene.cardIndex && scene.blocker < blockers.size()) { step(Block); break; }
                    if (!scene.cardIndex && !scene.checkedLifetime) { step(Hold); break; }
                    if (test.form == scene.currency && scene.blocker == blockers.size()) { step(Block); break; }
                    if (test.form == scene.currency && scene.blocker == blockers.size()+1) { step(Confirm); break; }
                }
                if (++scene.cardIndex == scene.cards.size()) {
                    --scene.cardIndex;
                    CloseTooltipMenus(true);
                    step(Empty);
                } else {
                    if (!scene.side && scene.cards[scene.cardIndex].owner != player->GetFormID()) {
                        CloseTooltipMenus(true);
                        scene.side = 1;
                    }
                    step(Select);
                }
                break;
            }
            case Block:
                if (scene.blocker == blockers.size()) {
                    const auto sample = Tip::Capture(menu,false);
                    if (!sample.selected || !Tip::TryQuantityMenu(menu,sample.data["row"]["count"])) { fail("수량 창 열기 실패"); break; }
                } else if (scene.blocker == 0) queue->AddMessage(RE::Console::MENU_NAME,RE::UI_MESSAGE_TYPE::kShow,nullptr);
                else if (scene.blocker == 1) RE::DebugMessageBox("SkyUI 툴팁 표시 시험");
                else RE::BookMenu::OpenMenuFromBaseForm(RE::TESForm::LookupByID<RE::TESObjectBOOK>(scene.book));
                step(Hidden);
                break;
            case Confirm:
                scene.actionCalled = Tip::SetConfirmation(menu,true);
                step(ReadConfirm);
                break;
            case ReadConfirm: {
                if (elapsed < 0.3) break;
                const auto sample = Tip::Capture(menu,false);
                record("거래 확인 카드 신호",nlohmann::json{{"called",scene.actionCalled},{"detected",sample.modal},
                    {"shown",SkyUiTooltip::Shown()}});
                if (scene.actionCalled && !Tip::SetConfirmation(menu,false)) { fail("확인 창 닫기 실패"); break; }
                if (sample.modal && SkyUiTooltip::Shown()) { fail("확인 창 감지 뒤 툴팁이 남음"); break; }
                ++scene.blocker;
                step(Select);
                break;
            }
            case Hidden: {
                const bool quantity = scene.blocker == blockers.size();
                const bool open = quantity ? Tip::Capture(menu,false).modal : ui->IsMenuOpen(blockers[scene.blocker]);
                if (!open || SkyUiTooltip::Shown() || !SkyUiTooltip::Applied().is_null()) break;
                record("가려짐", quantity ? "수량 창" : std::string(blockers[scene.blocker]));
                if (quantity) {
                    if (!Tip::CloseQuantityMenu(menu)) { fail("수량 창 닫기 실패"); break; }
                } else if (scene.blocker == 1) {
                    RE::MessageBoxMenu::SelectOption(0);
                } else close(blockers[scene.blocker]);
                ++scene.blocker;
                step(Select);
                break;
            }
            case Hold:
                SkyUiTooltip::HoldNextMeasurement();
                if (!select(scene.cards[1])) break;
                step(Change);
                break;
            case Change:
                if (!SkyUiTooltip::HasHeldMeasurement() || !select(test)) break;
                scene.discardedBefore = SkyUiTooltip::Discarded();
                SkyUiTooltip::ReleaseMeasurement();
                step(Discard);
                break;
            case Discard:
                if (SkyUiTooltip::Discarded() == scene.discardedBefore || !SkyUiTooltip::Applied().is_object()) break;
                record("늦은 응답 폐기",SkyUiTooltip::Discarded());
                SkyUiTooltip::HoldNextMeasurement();
                if (!select(scene.cards[1])) { fail("측정 중 닫기용 선택 실패"); break; }
                step(ClosePending);
                break;
            case ClosePending:
                if (!SkyUiTooltip::HasHeldMeasurement()) break;
                CloseTooltipMenus(true);
                step(WaitRestore);
                break;
            case WaitRestore:
                if (ui->IsMenuOpen(Tip::MenuName(menu)) || SkyUiTooltip::Shown()) break;
                openInventory();
                step(Restore);
                break;
            case Restore:
                if (!ui->IsMenuOpen(Tip::MenuName(menu)) || !select(test)) break;
                SkyUiTooltip::ReleaseMeasurement();
                scene.checkedLifetime = true;
                step(Observe);
                break;
            case Empty:
                if (ui->IsMenuOpen(Tip::MenuName(menu))) break;
                if (auto chest = scene.emptyChest.get()) RE::ContainerMenu::OpenMenu(chest.get(),RE::ContainerMenu::ContainerMode::kLoot);
                step(CloseEmpty);
                break;
            case CloseEmpty: {
                const auto sample = Tip::Capture(Tip::Menu::Container,true);
                const auto empty = scene.emptyChest.get();
                if (!empty || !sample.ready || sample.selected || SkyUiTooltip::Shown()) break;
                if (sample.data["partner"]["target"]["form"] != empty->GetFormID()) break;
                record("빈 상자 숨김",sample.data["selectedIndex"]);
                auto* currency = RE::TESForm::LookupByID<RE::TESBoundObject>(scene.currency);
                if (!currency) { fail("마지막 물건 시험용 화폐 없음"); break; }
                scene.currencyBeforeMove = player->GetItemCount(currency);
                empty->AddObjectToContainer(currency,nullptr,1,nullptr);
                RE::SendUIMessage::SendInventoryUpdateMessage(empty.get(),currency);
                refreshContainerList(empty.get());
                step(RemoveLast);
                break;
            }
            case RemoveLast: {
                const auto chest = scene.emptyChest.get();
                if (!chest) { fail("마지막 물건 시험 상자 없음"); break; }
                const auto seen = SkyUiTooltip::Applied();
                if (!seen.is_object() || seen["owner"] != chest->GetFormID() || seen["form"] != scene.currency) {
                    select({scene.currency,chest->GetFormID()});
                    break;
                }
                auto* currency = RE::TESForm::LookupByID<RE::TESBoundObject>(scene.currency);
                chest->RemoveItem(currency,1,RE::ITEM_REMOVE_REASON::kStoreInContainer,nullptr,player);
                RE::SendUIMessage::SendInventoryUpdateMessage(chest.get(),currency);
                refreshContainerList(chest.get());
                step(VerifyEmpty);
                break;
            }
            case VerifyEmpty: {
                const auto chest = scene.emptyChest.get();
                auto* currency = RE::TESForm::LookupByID<RE::TESBoundObject>(scene.currency);
                if (!chest || chest->GetInventoryCount() || player->GetItemCount(currency) != scene.currencyBeforeMove+1 ||
                    SkyUiTooltip::Shown() || Tip::Capture(menu,false).selected) break;
                record("마지막 물건 이동 뒤 숨김",true);
                CloseTooltipMenus(true);
                step(Rollback);
                break;
            }
            default: break;
            }
        }
