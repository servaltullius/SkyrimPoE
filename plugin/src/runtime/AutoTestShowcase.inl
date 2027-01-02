        // 연출 장면(-Only showcase). 이동과 표적, 동작 목록은 개발판 새 게임 시험(-Only dev10)도 함께 쓴다. 새 게임 세계의 야외에서 배포 코드의 연출 함수와 실제 시전을 차례로 실행해 화면으로 보게 한다.
        // 수치와 피해는 판정하지 않고, 실행하지 못한 장면만 실패로 적는다. 저장하지 않는다.
        constexpr float kShowcaseAhead = 380.0f;  // 연출 자리까지의 거리
        constexpr float kShowcaseRight = 160.0f;  // 3인칭에서 연출이 플레이어의 등에 가리지 않게 옮기는 거리
        // 역병의 전령 장면의 적 (앞, 오른쪽). 첫째가 죽는 적이고 나머지는 그로부터 70, 90, 110, 130 떨어진다.
        constexpr std::array kPlagueCrowd{ std::pair{ 0.0f, 0.0f }, std::pair{ 0.0f, 70.0f }, std::pair{ 90.0f, 0.0f }, std::pair{ 0.0f, -110.0f }, std::pair{ -130.0f, 0.0f } };

        // 회오리바람이 도는 동안 머리가 가슴에서 돌아간 각도의 범위(도, 왼쪽이 양수)
        struct HeadTurnRange
        {
            float low = 180.0f;
            float high = -180.0f;
            Clock::time_point from{};
            Clock::time_point nextTrace{};
            std::string trace;  // 0.25초마다 잰 각도. 자세로 얼마나 빨리 돌아오는지 본다
            float handsNear = 1000.0f;  // 두 손목 사이의 거리. 두 손으로 자루를 쥐는지 본다
            float handsFar = 0.0f;
            // 이동하며 도는 동안 몸과 디딘 앞꿈치가 땅 위를 지나간 거리
            std::optional<std::array<RE::NiPoint3, 3>> stepped;  // 몸, 오른발, 왼발
            float walked = 0.0f;
            float slid = 0.0f;
        };

        struct ShowcaseState
        {
            enum class Step { Travel, Arrive, Settle, Play };
            Step step = Step::Travel;
            Clock::time_point since{};
            Clock::time_point nextMenuClose{};
            Clock::time_point lastTick{};
            RE::FormID marker = 0;
            RE::NiPoint3 home{};
            float yaw = 0.0f;
            int scenes = 0;
            int shown = 0;
            Clock::time_point sceneStart{};
            GemsRetry clearHands{ 5 }, equipHand{ 5 }, drawHand{ 5 };
            bool cast = false;
            std::uint64_t casts = 0;
            std::uint64_t spins = 0;
            std::uint64_t spinHits = 0;
            double spinDealt = 0.0;        // 회전을 시작하기 전까지 타격으로 줄인 생명
            std::uint64_t spinWaived = 0;
            std::uint64_t poseFollowed = 0;
            std::uint64_t menuStops = 0;
            bool drainStamina = false;     // 매 틱 지구력을 0으로 둔다
            bool drainMagicka = false;
            bool keepWound = false;        // 매 틱 생명을 채우지 않는다. 회복량을 잴 때 쓴다
            bool keepMagicka = false;      // 매 틱 매지카를 채우지 않는다. 회전과 발동의 비용까지 볼 때 쓴다
            float staminaRateTaken = 0.0f;
            RE::NiPoint3 spinFrom{};       // 회전을 시작한 자리
            std::optional<float> runYaw;   // 달리며 도는 장면이 나아갈 방향
            HeadTurnRange head{};
            HeadTurnRange plainHead{};     // 볼 표적이 없을 때
            float freeLunge = 0.0f;     // 돌진을 붙들지 않은 일반 공격이 나아간 거리
            struct Reel
            {
                bool struck = false, stopped = false;
                // flagEnd는 엔진의 표시만, end는 그래프의 IsStaggering까지 꺼진 때. drawn은 바꾼 무기를 다 뽑은 때.
                Clock::time_point pressed{}, from{}, flagEnd{}, end{}, drawn{}, spun{};
                std::uint64_t ticks = 0;  // 다시 돌기 시작했을 때까지의 회전 타격
                RE::WEAPON_STATE weapon = RE::WEAPON_STATE::kDrawn;
            } reel{};
            bool letHeadTrack = false;  // 머리 추적을 막지 않으면 어떻게 되는지 견줄 때만 켠다
            BowGemRuntime::BowGemEffectCount rainBefore{};
            std::uint64_t shotCursor = 0;
            std::vector<RE::SpellItem*> frenzyTaken;
            std::optional<float> zoomBefore;
            std::optional<RE::NiPoint2> cameraTurn;  // 몸은 그대로 두고 카메라만 돌리는 각도(좌우, 위아래)
            float lookDown = 0.06f;                  // 장면을 시작할 때 내려다보는 각도
            std::size_t crowdFrom = 0;     // 한 장면에만 세우는 적이 g_melee.targets에서 시작하는 자리
            RE::ActorHandle fighter{};     // AI를 끄지 않고 싸우게 두는 적
            RE::ActorHandle pinned{};      // pinnedAt에 붙들어 두는 적
            RE::NiPoint3 pinnedAt{};
            float pinnedLife = 0.0f;       // 0보다 크면 붙들어 둔 적의 생명을 이보다 높지 않게 둔다
            std::optional<RE::NiPoint3> facing;  // 때리거나 쏘는 동안 붙들어 둘 플레이어의 방향
            float turnedDeg = 0.0f;        // 붙드는 동안 가장 크게 밀려난 각도
            RE::FormID summoned = 0;       // 장면이 소환한 액터의 원형. 명령받는 액터로 등록되기 전에도 치우지 않는다
            std::optional<bool> godModeBefore;
            std::optional<Clock::time_point> panelUntil;  // 연 패널을 닫을 때. 패널은 게임을 멈춰 장면으로는 닫지 못한다
            std::optional<Clock::time_point> panelScriptAt;  // 연 패널이 그려진 뒤 panelScript를 돌릴 때
            std::string panelScript;
            NativeAttackRuntime::TriggerCounts heraldsBefore{};
            std::uint64_t boltsBefore = 0;
            std::vector<RE::NiPoint3> crowdAt;  // 적을 세운 자리
            std::uint64_t triggers = 0;         // 장면을 시작할 때까지의 발동 수
            Clock::time_point nextBeat{};       // 되풀이하는 동작의 다음 때
            unsigned beats = 0;
            std::map<RE::FormID, float> lifeSeen;  // 바로 앞 프레임에 본 표적의 생명
            bool guarded = false;               // 세운 적이 모두 막는다
            bool guardChain = false;            // 내장 적출의 연타가 열리면 막기 시작한다
            bool bracing = false;               // 플레이어가 방패를 들고 버틴다
            bool lively = false;                // 세운 적이 숨 쉬고 움찔한다. AI를 끄면 동작까지 멈춘다
            float refillLife = 0.0f;            // 0보다 크면 최대 생명이 이 값 이상인 적은 절반까지 줄 때마다 다시 채운다
            std::map<RE::FormID, float> wounds; // 이 장면에서 줄어든 표적의 생명. 그 사이 회복한 것은 빼지 않는다
            std::uint32_t bent = 0;             // 장면을 시작할 때까지 꺾어서 그린 몸
            float hardestHit = 0.0f;            // 한 프레임에 가장 크게 줄어든 표적의 생명. 이어지는 피해가 섞이지 않는다
            double damageAtCast = 0.0;          // 마지막 손 시전 때 젬의 계산 피해
            float plainHit = 0.0f;              // 견줄 때 앞 장면의 hardestHit와 damageAtCast
            double plainDamage = 0.0;
            bool guardsLogged = false;          // 화살을 맞는 표적의 방어를 한 번 적었는지
            bool totemStruck = false;           // 적이 토템을 때렸는지
            double offeringAtCast = 0.0;        // 마지막 손 시전 직후 공물의 남은 시간
            double totemLeft = 0.0;             // 저장하기 직전 토템의 남은 시간
            bool totemSaved = false;
            std::vector<RE::ObjectRefHandle> litter;  // 토템 자리에 흩어 놓은 무기와 화살
            // 치명타 시 시전 측정을 시작한 때의 값. seen은 마지막으로 본 에너지, gains는 그때부터 오른 몫, hit부터 perCrit까지는 도는 동안의 능력치와 그것으로 계산한 치명타 한 번의 몫이다.
            struct CocMark
            {
                Clock::time_point at{};
                CycloneTelemetry spin{};
                double energy = 0.0;
                std::uint32_t triggers = 0, skipped = 0;
                double seen = 0.0, hit = 0.0, critPct = 0.0, mult = 1.0, perCrit = 0.0;
                std::vector<double> gains;
            } coc{};
            // 카메라를 세워 둔 동안 카메라와 캐릭터가 한 갱신에 옮겨 간 가장 먼 거리
            struct CameraWatch
            {
                unsigned ticks = 0, closing = 0, cropped = 0;
                float slowest = 1.0f, lowest = 0.0f;  // lowest는 넓은 장면에서 두 발과 발끝이 가장 낮았던 자리. 1이 화면의 맨 아래다
                float brushed = std::numeric_limits<float>::max();  // 다가서는 카메라가 다른 사람의 머리에 가장 가까웠던 거리
                float step = 0.0f, turnedDeg = 0.0f, leap = 0.0f, away = 0.0f, distance = 0.0f, halfHeight = 0.0f;
                bool settled = false;
                RE::NiPoint3 at{}, forward{}, player{};
            } camera{};
            std::string scene;                 // 지금 장면의 이름
            HitImpact::Stats impacts{};        // 이 장면이 시작할 때까지의 맞은 반응
            HitReaction::Stats reactions{};
            std::vector<std::string> failures;
            bool reported = false;
        } g_showcase;

        // 프렌지는 능력 주문이 플레이어에게 있는 동안 대검에 붉은 칼을 겹쳐 씌운다. 그 칼은 효과만 걷어서는 떨어지지 않는다.
        // 플레이어가 대검으로 회오리바람을 돌리는 때는 프렌지가 꺼진 때뿐이라 장면도 주문을 뺀 채로 찍는다.
        void TakeShowcaseFrenzy(RE::PlayerCharacter* player)
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* effect = data ? data->LookupForm<RE::EffectSetting>(kFrenzyEffectLocalId, kFrenzyPlugin) : nullptr;
            if (!effect) return;
            for (auto* spell : player->GetActorRuntimeData().addedSpells) {
                if (spell && std::ranges::any_of(spell->effects, [&](const RE::Effect* e) { return e && e->baseEffect == effect; })) {
                    g_showcase.frenzyTaken.push_back(spell);
                }
            }
            for (auto* spell : g_showcase.frenzyTaken) player->RemoveSpell(spell);
        }

        void ReturnShowcaseFrenzy()
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            for (auto* spell : std::exchange(g_showcase.frenzyTaken, {})) {
                if (player) player->AddSpell(spell);
            }
        }

        // 온몸이 보이게 3인칭 카메라를 가장 멀리 뺀다.
        void PullShowcaseCamera(bool away)
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            auto* view = camera ? static_cast<RE::ThirdPersonState*>(camera->GetRuntimeData().cameraStates[RE::CameraStates::kThirdPerson].get()) : nullptr;
            if (!view) return;
            if (away) {
                if (!g_showcase.zoomBefore) g_showcase.zoomBefore = view->targetZoomOffset;
                view->targetZoomOffset = 1.0f;
            } else if (const auto before = std::exchange(g_showcase.zoomBefore, std::nullopt)) {
                view->targetZoomOffset = *before;
            }
        }

        // 바로 뒤에서 보면 몸이 스킬을 가린다. 카메라만 옆으로 돌리면 조준은 몸의 방향을 따르므로 그대로 맞는다.
        void TurnShowcaseCamera()
        {
            auto* camera = RE::PlayerCamera::GetSingleton();
            if (!g_showcase.cameraTurn || !camera || !camera->IsInThirdPerson()) return;
            auto* view = static_cast<RE::ThirdPersonState*>(camera->currentState.get());
            view->freeRotationEnabled = true;
            view->freeRotation = *g_showcase.cameraTurn;
        }

        void StopShowcaseCameraTurn()
        {
            if (!std::exchange(g_showcase.cameraTurn, std::nullopt)) return;
            if (auto* camera = RE::PlayerCamera::GetSingleton(); camera && camera->IsInThirdPerson())
                static_cast<RE::ThirdPersonState*>(camera->currentState.get())->ResetFreeRotation();
        }

        void FinishShowcase(const std::string& reason)
        {
            ReleaseMeleeState();
            StopShowcaseCameraTurn();
            CombatHooks::SetTestCritOverride(-1);
            if (g_config && std::exchange(g_hasSavedEnforceGemReq, false)) g_config->enforceGemRequirements = g_savedEnforceGemReq;
            ReturnShowcaseFrenzy();
            PullShowcaseCamera(false);
            if (auto* controls = RE::PlayerControls::GetSingleton()) controls->data.autoMove = false;
            if (std::exchange(g_showcase.reported, true)) return;
            auto& show = g_showcase;
            const bool complete = show.scenes > 0 && show.shown == show.scenes;
            Check("SH_Played", complete && show.failures.empty(), std::format("장면 {}/{}, 실행하지 못함 [{}]. {}",
                show.shown, show.scenes, JoinStrings(show.failures, " / "), reason));
        }

        void ShowcaseFailed(std::string detail)
        {
            LogInfo(std::format("showcase 실패: {}", detail));
            g_showcase.failures.push_back(std::move(detail));
        }

        std::optional<float> HeadYawFromChest(RE::PlayerCharacter* player)
        {
            auto* root = player->Get3D(false);
            const auto* chest = root ? root->GetObjectByName("NPC Spine2 [Spn2]") : nullptr;
            const auto* head = root ? root->GetObjectByName("NPC Head [Head]") : nullptr;
            if (!chest || !head) return std::nullopt;
            const auto facing = (chest->world.rotate.Transpose() * head->world.rotate) * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            return RE::rad_to_deg(std::atan2(-facing.x, facing.y));
        }

        void SampleShowcaseHead(RE::PlayerCharacter* player, Clock::time_point now)
        {
            auto& range = g_showcase.head;
            if (!CycloneRuntime::IsActive()) return;
            if (g_showcase.letHeadTrack) HeadTracking::Suppress(player, false);
            if (range.from == Clock::time_point{}) range.from = now + std::chrono::milliseconds(700);  // 자세가 섞이는 동안은 뺀다
            const auto yaw = HeadYawFromChest(player);
            if (yaw && now >= range.nextTrace) {
                range.nextTrace = now + std::chrono::milliseconds(250);
                range.trace += std::format(" {:.0f}", *yaw);
            }
            if (now < range.from) return;
            if (yaw) {
                range.low = std::min(range.low, *yaw);
                range.high = std::max(range.high, *yaw);
            }
            auto* root = player->Get3D(false);
            const auto* left = root ? root->GetObjectByName("NPC L Hand [LHnd]") : nullptr;
            const auto* right = root ? root->GetObjectByName("NPC R Hand [RHnd]") : nullptr;
            if (left && right) {
                const float apart = left->world.translate.GetDistance(right->world.translate) / player->GetScale();
                range.handsNear = std::min(range.handsNear, apart);
                range.handsFar = std::max(range.handsFar, apart);
            }
            const auto* rightToe = root ? root->GetObjectByName("NPC R Toe0 [RToe]") : nullptr;
            const auto* leftToe = root ? root->GetObjectByName("NPC L Toe0 [LToe]") : nullptr;
            if (leftToe && rightToe) {
                const std::array at{ player->GetPosition(), rightToe->world.translate, leftToe->world.translate };
                if (const auto from = std::exchange(range.stepped, at)) {
                    const auto across = [&](std::size_t i) { return std::hypot(at[i].x - (*from)[i].x, at[i].y - (*from)[i].y); };
                    // 든 발은 앞으로 나가므로 낮은 발만 본다.
                    range.walked += across(0);
                    range.slid += across(at[1].z < at[2].z ? 1 : 2);
                }
            }
        }

        // 머리 추적이 바라볼 표적을 정하거나(true) 지운다.
        void LookAtShowcaseTarget(RE::PlayerCharacter* player, bool look)
        {
            auto* process = player->GetActorRuntimeData().currentProcess;
            const auto target = look && !g_melee.targets.empty() ? g_melee.targets.back().get() : RE::NiPointer<RE::Actor>{};
            if (process && process->high) process->high->SetHeadtrackTarget(RE::HighProcessData::HEAD_TRACK_TYPE::kScript, target.get());
        }

        // 화살비나 우박이 스킬로 나갈 조건. 평범한 발사로 나갔을 때 어디서 걸렸는지 가른다.
        std::string DescribeShowcaseRain(bool bolt)
        {
            const auto stats = BowCombatRuntime::Snapshot();
            const auto slot = SaveLoad::SelectedRain(bolt);
            if (!stats || !slot) return std::format("능력치 {}, 고른 칸 {}", static_cast<bool>(stats), slot.has_value());
            const auto gem = Core::ResolveBowGemStats(*g_dataPack, slot->gem.gemId, slot->gem.level, stats->requiredAttributeSkillLevels, slot->gem.quality);
            const auto cost = BowCombatRuntime::DescribeCost(gem, {}, stats.get());
            const auto hail = BowCombatRuntime::HailStatus(slot->gem.instanceId);
            return std::format("준비 {}, 젬 수치 {}, 매지카 {:.1f}(모자람 {}), 우박 장전 {}/{}",
                static_cast<int>(BowCombatRuntime::Readiness(*slot, stats.get())), gem.has_value(), cost.cost.magicka, cost.insufficientMagicka,
                hail.loaded, hail.capacity);
        }

        double ShowcaseSceneSec() { return std::chrono::duration<double>(Clock::now() - g_showcase.sceneStart).count(); }

        // 연출 자리 기준 (앞, 오른쪽)의 바닥에서 lift만큼 위
        RE::NiPoint3 ShowcaseSpot(RE::PlayerCharacter* player, float forward, float side = 0.0f, float lift = 0.0f)
        {
            constexpr float kProbeLift = 120.0f;
            const auto* camera = RE::PlayerCamera::GetSingleton();
            if (!camera || !camera->IsInFirstPerson()) side += kShowcaseRight;
            auto at = SpellsPointAtYaw(g_showcase.home, g_showcase.yaw, forward, side, kProbeLift);
            const float z = ProjectileRuntime::GroundZ(player, at);
            at.z = (std::isfinite(z) ? z : g_showcase.home.z) + lift;
            return at;
        }

        // 표적이 아닌 액터를 치우고 체력을 채운다. 들짐승이 플레이어를 두 번 들이받으면 죽고, 엔진이 다른 모드의 저장을 불러와 시험이 끊긴다.
        // 플레이어가 부른 소환수. 장비 장면이 불러 세우므로 주변 액터를 치울 때 남긴다.
        std::vector<RE::NiPointer<RE::Actor>> ShowcaseMinions(RE::PlayerCharacter* player)
        {
            std::vector<RE::NiPointer<RE::Actor>> minions;
            const auto* process = player->GetActorRuntimeData().currentProcess;
            if (!process || !process->middleHigh) return minions;
            for (const auto& minion : process->middleHigh->commandedActors) {
                if (auto actor = minion.commandedActor.get(); actor && !actor->IsDead() && !actor->IsDisabled()) minions.push_back(std::move(actor));
            }
            return minions;
        }

        std::optional<RE::NiPoint3> BoneAt(const RE::Actor& actor, const char* name)
        {
            auto* root = actor.Get3D(false);
            const auto* bone = root ? root->GetObjectByName(name) : nullptr;
            return bone ? std::optional{ bone->world.translate } : std::nullopt;
        }

        void SampleShowcaseCamera(const RE::PlayerCharacter* player)
        {
            const auto* camera = RE::PlayerCamera::GetSingleton();
            const auto* eye = RE::Main::WorldRootCamera();
            if (!camera || !camera->cameraRoot || !eye) return;
            auto& seen = g_showcase.camera;
            const auto& at = eye->world.translate;  // SmoothCam은 화면을 그리는 카메라의 자리를 따로 쓴다
            const auto forward = camera->cameraRoot->world.rotate * RE::NiPoint3{ 0.0f, 1.0f, 0.0f };
            const auto here = player->GetPosition();
            const bool settled = CameraHold::Settled();
            seen.closing += CameraHold::Closing();
            seen.slowest = std::min(seen.slowest, RE::BSTimer::QGlobalTimeMultiplier());
            if (settled && seen.settled) {
                ++seen.ticks;
                seen.step = std::max(seen.step, at.GetDistance(seen.at));
                seen.turnedDeg = std::max(seen.turnedDeg, RE::rad_to_deg(std::acos(std::clamp(forward.Dot(seen.forward), -1.0f, 1.0f))));
                seen.leap = std::max(seen.leap, here.GetDistance(seen.player));
                seen.away = std::max(seen.away, at.GetDistance(here));
                seen.distance = std::max(seen.distance, CameraHold::Distance());
                const auto& view = eye->GetRuntimeData2().viewFrustum;
                seen.halfHeight = (view.fTop - view.fBottom) / 2;
                if (!CameraHold::Closing() && seen.halfHeight > 0.0f) {
                    const auto below = camera->cameraRoot->world.rotate * RE::NiPoint3{ 0.0f, 0.0f, -1.0f };
                    float low = 0.0f;
                    for (const char* bone : { "NPC L Foot [Lft ]", "NPC R Foot [Rft ]", "NPC L Toe0 [LToe]", "NPC R Toe0 [RToe]" }) {
                        const auto way = BoneAt(*player, bone).value_or(here) - at;
                        const float ahead = way.Dot(forward);
                        low = std::max(low, ahead > 1.0f ? way.Dot(below) / ahead / seen.halfHeight : 9.0f);
                    }
                    seen.lowest = std::max(seen.lowest, low);
                    seen.cropped += low > 1.0f;
                }
            }
            if (CameraHold::Closing())
                for (const auto& handle : g_melee.targets)
                    if (const auto foe = handle.get())
                        if (const auto head = BoneAt(*foe, "NPC Head [Head]")) seen.brushed = std::min(seen.brushed, head->GetDistance(at));
            seen.settled = settled;
            seen.at = at;
            seen.forward = forward;
            seen.player = here;
        }

        // 적이 숨 쉬고 움찔하되 걷거나 때리지 않게 한다. AI를 끄면 동작까지 멈춰 맞아도 마네킹처럼 서 있고, SetRestrained로
        // 묶으면 엔진이 비틀거림을 거절한다.
        void HoldShowcaseFoe(RE::Actor& foe, bool hold)
        {
            using Flag = RE::Actor::BOOL_FLAGS;
            foe.GetActorRuntimeData().boolFlags.set(hold, Flag::kAttackingDisabled, Flag::kCastingDisabled);
            constexpr auto kStill = static_cast<RE::ACTOR_LIFE_STATE>(9);  // SetDontMove가 쓰는 생존 상태
            const auto* state = foe.AsActorState();
            if (!state || (state->GetLifeState() == kStill) == hold) return;
            static const REL::Relocation<void(RE::Actor*, bool)> dontMove{ REL::ID(Addresses::kAeDontMoveId) };
            dontMove(&foe, hold);
        }

        void KeepShowcaseFoes()
        {
            if (g_showcase.guardChain && CameraHold::Active()) g_showcase.guarded = true;
            for (std::size_t i = 0; i < g_melee.targets.size(); ++i) {
                const auto& handle = g_melee.targets[i];
                const auto foe = handle.get();
                if (!foe || foe->IsDead() || handle == g_showcase.fighter || handle == g_showcase.pinned) continue;
                HoldShowcaseFoe(*foe, true);
                if (!foe->IsAIEnabled()) foe->EnableAI(true);
                // 막은 타격은 평타처럼 막히므로(결정 66) 스킬이 보이지 않는다. 시연의 적은 막는 장면에서만 막는다.
                if (foe->IsBlocking() != g_showcase.guarded) {
                    foe->AsActorState()->actorState2.wantBlocking = g_showcase.guarded;
                    (void)foe->NotifyAnimationGraph(g_showcase.guarded ? "blockStart" : "blockStop");
                }
                constexpr float kStray = 120.0f;  // 비틀거려 밀려난 만큼은 그대로 둔다
                if (i < g_showcase.crowdAt.size() && foe->GetPosition().GetDistance(g_showcase.crowdAt[i]) > kStray) foe->SetPosition(g_showcase.crowdAt[i], true);
                auto* values = foe->AsActorValueOwner();
                const float most = values->GetPermanentActorValue(RE::ActorValue::kHealth), left = values->GetActorValue(RE::ActorValue::kHealth);
                if (g_showcase.refillLife <= 0.0f || most < g_showcase.refillLife || left > most * 0.5f) continue;
                values->RestoreActorValue(RE::ActorValue::kHealth, most - left);
                g_showcase.lifeSeen[foe->GetFormID()] = most;
            }
        }

        void ProtectShowcase(RE::PlayerCharacter* player)
        {
            constexpr float kRadius = 5000.0f;
            TurnShowcaseCamera();
            RestorePlayerVitals(player, !g_showcase.keepMagicka, !g_showcase.keepWound);
            if (auto* values = player->AsActorValueOwner()) {
                const auto drain = [&](RE::ActorValue value) { values->DamageActorValue(value, std::max(0.0f, values->GetActorValue(value))); };
                if (g_showcase.drainStamina) drain(RE::ActorValue::kStamina);
                if (g_showcase.drainMagicka) drain(RE::ActorValue::kMagicka);
            }
            // 시험을 보는 사람이 마우스를 건드리면 몸이 돌아 공격이 빗나간다.
            if (g_showcase.facing) {
                const float turned = std::abs(std::remainder(player->GetAngleZ() - g_showcase.facing->z, 2.0f * std::numbers::pi_v<float>));
                g_showcase.turnedDeg = std::max(g_showcase.turnedDeg, turned * 180.0f / std::numbers::pi_v<float>);
                player->SetAngle(*g_showcase.facing);
            }
            // 걷던 적은 AI를 꺼도 걷던 동작이 이어져 자리에서 밀려난다.
            if (const auto pinned = g_showcase.pinned.get(); pinned && !pinned->IsDead()) {
                const auto& at = g_showcase.pinnedAt;
                const auto now = pinned->GetPosition();
                if (std::hypot(now.x - at.x, now.y - at.y) > 2.0f) pinned->SetPosition(at, true);
                // 목록의 물약 모드는 생명이 절반 아래인 적 열에 넷에게 물약을 먹인다. 때리기 전에 차오르면 다시 낮춘다.
                auto* values = pinned->AsActorValueOwner();
                if (const float over = values->GetActorValue(RE::ActorValue::kHealth) - g_showcase.pinnedLife; g_showcase.pinnedLife > 0.0f && over > 0.0f)
                    values->DamageActorValue(RE::ActorValue::kHealth, over);
            }
            for (const auto& handle : g_melee.targets) {
                const auto target = handle.get();
                if (!target) continue;
                const float life = target->AsActorValueOwner()->GetActorValue(RE::ActorValue::kHealth);
                const auto [seen, fresh] = g_showcase.lifeSeen.try_emplace(target->GetFormID(), life);
                const float lost = fresh ? 0.0f : std::exchange(seen->second, life) - life;
                g_showcase.hardestHit = std::max(g_showcase.hardestHit, lost);
                if (lost > 0.01f) g_showcase.wounds[target->GetFormID()] += lost;
            }
            if (g_showcase.lively) KeepShowcaseFoes();
            // 왼손 버튼은 다른 모드가 공격이나 흘리기로 바꾸기도 한다. 방어 자세를 바로 잡는다.
            if (g_showcase.bracing) {
                player->AsActorState()->actorState2.wantBlocking = 1;
                if (!player->IsBlocking()) (void)player->NotifyAnimationGraph("blockStart");
            }
            // 꺼 둔 표적의 AI가 장면 도중에 다시 켜지면 플레이어를 때려눕혀 활을 쏘지 못한다.
            for (const auto& handle : g_melee.targets) {
                if (handle == g_showcase.fighter || g_showcase.lively) continue;
                if (const auto target = handle.get(); target && target->IsAIEnabled()) {
                    LogInfo(std::format("showcase: 표적 {:08X}의 AI가 켜져 다시 끔.", target->GetFormID()));
                    target->EnableAI(false);
                    target->StopCombat();
                }
            }
            auto* lists = RE::ProcessLists::GetSingleton();
            if (!lists) return;
            const auto minions = ShowcaseMinions(player);
            std::vector<RE::NiPointer<RE::Actor>> outsiders;
            for (const auto& handle : lists->highActorHandles) {
                const auto actor = handle.get();
                if (!actor || actor.get() == player || actor->IsDisabled() || std::ranges::contains(g_melee.targets, handle) || TotemRuntime::IsTotem(actor.get()) ||
                    std::ranges::contains(minions, actor) || (g_showcase.summoned && actor->GetActorBase() && actor->GetActorBase()->GetFormID() == g_showcase.summoned) ||
                    actor->GetPosition().GetDistance(player->GetPosition()) > kRadius) continue;
                outsiders.push_back(actor);
            }
            for (const auto& actor : outsiders) {
                LogInfo(std::format("showcase: 주변 액터 {:08X} '{}' 치움(적대 {}, 거리 {:.0f}).", actor->GetFormID(), actor->GetDisplayFullName(),
                    actor->IsHostileToActor(player), actor->GetPosition().GetDistance(player->GetPosition())));
                actor->StopCombat();
                actor->Disable();
            }
        }

        // 지금 자리 둘레에서 카메라가 물러날 뒤쪽까지 평평하고 트인 땅
        std::optional<RE::NiPoint3> OpenShowcaseGround(RE::PlayerCharacter* player)
        {
            auto* tes = RE::TES::GetSingleton();
            if (!tes) return std::nullopt;
            const auto around = [](const RE::NiPoint3& at, float radius, int step, int steps, float height) {
                const float angle = static_cast<float>(step) * 2.0f * std::numbers::pi_v<float> / static_cast<float>(steps);
                return RE::NiPoint3{ at.x + std::sin(angle) * radius, at.y + std::cos(angle) * radius, at.z + height };
            };
            struct Ground { RE::NiPoint3 at; float score; };
            std::vector<Ground> grounds;
            const auto start = player->GetPosition();
            constexpr float kStep = 400.0f;
            for (int gx = -8; gx <= 8; ++gx) {
                for (int gy = -8; gy <= 8; ++gy) {
                    Ground ground{ { start.x + static_cast<float>(gx) * kStep, start.y + static_cast<float>(gy) * kStep, start.z }, 0.0f };
                    float land = 0.0f;
                    if (!tes->GetLandHeight(ground.at, land)) continue;
                    ground.at.z = land;
                    if (auto* cell = tes->GetCell(ground.at); cell && tes->GetWaterHeight(ground.at, cell) > land) continue;
                    bool known = true;
                    for (const float radius : { 200.0f, 450.0f, 700.0f }) {
                        for (int i = 0; i < 12 && known; ++i) {
                            float z = 0.0f;
                            known = tes->GetLandHeight(around(ground.at, radius, i, 12, 0.0f), z);
                            ground.score = std::max(ground.score, std::abs(z - ground.at.z));
                        }
                    }
                    if (known) grounds.push_back(ground);
                }
            }
            std::ranges::sort(grounds, {}, &Ground::score);
            grounds.resize(std::min<std::size_t>(grounds.size(), 40));
            for (auto& ground : grounds) {
                for (int i = 0; i < 16; ++i) {
                    for (const float height : { 60.0f, 170.0f }) {
                        constexpr float kClear = 800.0f;
                        const auto side = CastSpellsRay(player, around(ground.at, 0.0f, i, 16, height), around(ground.at, kClear, i, 16, height));
                        if (side.blocked && !side.actor) ground.score += (kClear - side.hitDistance) / 8.0f;
                    }
                    // 바위와 물건 더미는 땅 높이에 나오지 않는다.
                    const auto down = around(ground.at, i % 2 ? 380.0f : 180.0f, i, 16, 0.0f);
                    float land = down.z;
                    (void)tes->GetLandHeight(down, land);
                    const auto top = CastSpellsRay(player, { down.x, down.y, land + 500.0f }, { down.x, down.y, land - 40.0f });
                    if (top.blocked && !top.actor && top.hitDistance < 470.0f) ground.score += 60.0f;
                }
            }
            if (grounds.empty()) return std::nullopt;
            const auto& best = *std::ranges::min_element(grounds, {}, &Ground::score);
            LogInfo(std::format("showcase: 트인 땅 ({:.0f}, {:.0f}, {:.0f}), 거리 {:.0f}, 점수 {:.0f}.", best.at.x, best.at.y, best.at.z,
                best.at.GetDistance(start), best.score));
            return best.at;
        }

        // 가장 평평하고 앞이 트인 방향
        float FlattestShowcaseYaw(RE::PlayerCharacter* player)
        {
            float best = player->GetAngleZ(), lowest = std::numeric_limits<float>::max();
            for (int i = 0; i < 16; ++i) {
                const float yaw = static_cast<float>(i) * std::numbers::pi_v<float> / 8.0f;
                float worst = 0.0f;
                for (float forward = 100.0f; forward <= 700.0f; forward += 150.0f) {
                    for (const float side : { -200.0f, 0.0f, 200.0f, 400.0f }) {
                        const float z = ProjectileRuntime::GroundZ(player, SpellsPointAtYaw(g_showcase.home, yaw, forward, side, 120.0f));
                        worst = std::max(worst, std::isfinite(z) ? std::abs(z - g_showcase.home.z) : 500.0f);
                    }
                }
                const auto sight = CastSpellsRay(player, SpellsPointAtYaw(g_showcase.home, yaw, 60.0f, 0.0f, 110.0f),
                    SpellsPointAtYaw(g_showcase.home, yaw, 900.0f, 0.0f, 110.0f));
                if (sight.checked && sight.hitDistance > 0.0f && sight.hitDistance < 800.0f) worst += 500.0f;
                if (worst < lowest) {
                    lowest = worst;
                    best = yaw;
                }
            }
            LogInfo(std::format("showcase: 방향 {:.2f}, 높이차 최대 {:.0f}.", best, lowest));
            return best;
        }

        // 달리며 도는 장면이 나아갈 방향. 바닥이 이어지고 가장 멀리까지 막히지 않은 쪽을 고른다.
        float LongestShowcaseRunYaw(RE::PlayerCharacter* player)
        {
            constexpr float kFar = 1500.0f, kStep = 150.0f, kRise = 45.0f;
            float best = g_showcase.yaw, longest = -1.0f;
            for (int i = 0; i < 16; ++i) {
                const float yaw = static_cast<float>(i) * std::numbers::pi_v<float> / 8.0f;
                float clear = kFar, z = g_showcase.home.z;
                for (float forward = kStep; forward <= clear; forward += kStep) {
                    const auto at = SpellsPointAtYaw({ g_showcase.home.x, g_showcase.home.y, z }, yaw, forward, 0.0f, 120.0f);
                    const float ground = ProjectileRuntime::GroundZ(player, at);
                    if (!std::isfinite(ground) || std::abs(ground - z) > kRise) clear = forward - kStep;
                    else z = ground;
                }
                for (const float side : { -70.0f, 0.0f, 70.0f }) {
                    for (const float height : { 60.0f, 110.0f }) {
                        const auto ray = CastSpellsRay(player, SpellsPointAtYaw(g_showcase.home, yaw, 40.0f, side, height),
                            SpellsPointAtYaw(g_showcase.home, yaw, kFar, side, height));
                        if (ray.blocked) clear = std::min(clear, ray.hitDistance);
                    }
                }
                if (clear > longest) {
                    longest = clear;
                    best = yaw;
                }
            }
            LogInfo(std::format("showcase: 달릴 방향 {:.2f}, 트인 거리 {:.0f}.", best, longest));
            return best;
        }

        // 다리가 풀에 가려지지 않게 둘레의 풀을 걷는다.
        void ClearShowcaseGrass()
        {
            const auto* tes = RE::TES::GetSingleton();
            auto* grass = RE::BGSGrassManager::GetSingleton();
            const auto* grid = tes ? tes->gridCells : nullptr;
            if (!grass || !grid) return;
            for (std::uint32_t x = 0; x < grid->length; ++x) {
                for (std::uint32_t y = 0; y < grid->length; ++y) {
                    if (auto* cell = grid->GetCell(x, y); cell && cell->IsAttached()) grass->RemoveCellGrass(cell);
                }
            }
        }

        void SetShowcaseGem(std::uint8_t slot, std::string_view gemId, std::uint8_t gemLevel = 1, std::uint32_t exileLevel = 60)
        {
            SaveLoad::UpdateState([&](PersistentState& st) {
                st.exileLevel = exileLevel;
                st.slots[slot] = { .slotIndex = slot, .occupied = true, .gem = Core::GemInstance{ .instanceId = st.nextGemInstanceId++,
                    .gemId = std::string(gemId), .level = gemLevel, .quality = 0, .xp = 0, .socketCount = 2 } };
                if (slot == kBowRootSlot) st.inputAssignments[static_cast<std::size_t>(Core::SkillInputSlot::BowRelease)] = slot;
            });
            SaveLoad::SyncStateToStatEngine();
        }

        // 손에 든 대리 주문을 실제로 한 번 시전한다. 준비가 끝날 때까지 갱신마다 부른다.
        void PumpShowcaseCast(RE::PlayerCharacter* player, std::string_view gemId, std::uint8_t slot = 0, bool keepAim = false)
        {
            auto& show = g_showcase;
            if (show.cast) return;
            std::string failure;
            if (!PumpHandProxy(*player, slot, show.clearHands, show.equipHand, show.drawHand, ShowcaseSceneSec(), failure)) {
                if (!failure.empty()) {
                    show.cast = true;
                    ShowcaseFailed(std::format("{} 준비: {}", gemId, failure));
                }
                return;
            }
            show.cast = true;
            if (!keepAim) AimPlayerAtPoint(player, ShowcaseSpot(player, kShowcaseAhead, 0.0f, 70.0f));
            auto* caster = player->GetMagicCaster(RE::MagicSystem::CastingSource::kRightHand);
            auto* proxy = FormIds::Lookup<RE::SpellItem>(FormIds::kProxySpells[slot]);
            float strength = 0.0f;
            auto reason = RE::MagicSystem::CannotCastReason::kOK;
            if (!caster || !proxy || !caster->CheckCast(proxy, false, &strength, &reason, false)) {
                ShowcaseFailed(std::format("{} 시전 거부 {}", gemId, static_cast<std::uint32_t>(reason)));
                return;
            }
            caster->SpellCast(true, 0, proxy);
            LogInfo(std::format("showcase 시전 {} {:.2f}초, 시전 수 {}→{}.", gemId, ShowcaseSceneSec(), show.casts, ProxySpellRuntime::HandCastCount()));
        }

        // 연출 장면을 순서대로 적는 도구. 연출 장면과 장비 장면이 함께 쓴다.
        struct ShowcaseScript
        {
            using Act = std::function<void(RE::PlayerCharacter*)>;
            using K = MeleeProbeAction::Kind;
            // Edge는 중심이 반경 밖이고 몸만 닿는 적이다(결정 537). Fights는 AI를 끄지 않아 움직이고 막으므로 맞았는지만 본다.
            // Lunges는 돌진을 붙들지 않으면 앞의 적을 놓치는지 견주는 장면이라 기록만 한다.
            enum class Foe { Near, Edge, Fights, Lunges, Neutral };  // Neutral은 적대로 만들지 않고 세운다
            static constexpr float kReach = 90.0f;
            static constexpr float kSpinRadius = 150.0f;

            std::vector<MeleeProbeAction> list;
            std::optional<float> hour;  // 긴 시연은 하루가 저문다. 장면마다 이 시각으로 되돌려 끝까지 같은 빛에서 본다.

            void Custom(Act fn) { list.push_back({ .kind = K::Custom, .run = std::move(fn) }); }
            void Wait(float sec, Act each = {}) { list.push_back({ .kind = K::Wait, .value = sec, .run = std::move(each) }); }

            void Title(std::string name)
            {
                ++g_showcase.scenes;
                Custom([name, hour = hour](RE::PlayerCharacter* p) {
                    auto& show = g_showcase;
                    show.sceneStart = Clock::now();
                    if (auto* calendar = RE::Calendar::GetSingleton(); hour && calendar && calendar->gameHour) calendar->gameHour->value = *hour;
                    if (p->GetPosition().GetDistance(show.home) > 60.0f) p->SetPosition(show.home, true);
                    p->SetAngle({ show.lookDown, 0.0f, show.yaw });
                    RestorePlayerVitals(p, true, true);
                    if (auto* values = p->AsActorValueOwner()) {
                        // A power attack leaves the player winded, and the engine then turns the next scene's hold into a light attack.
                        values->RestoreActorValue(RE::ActorValue::kStamina, std::max(0.0f,
                            values->GetPermanentActorValue(RE::ActorValue::kStamina) - values->GetActorValue(RE::ActorValue::kStamina)));
                    }
                    const auto impact = HitImpact::GetStatsForTest();
                    if (const auto& was = show.impacts; !show.scene.empty() && impact.jolts + impact.marks + impact.held + impact.byEngine + impact.landed + impact.blocked > was.jolts + was.marks + was.held + was.byEngine + was.landed + was.blocked) {
                        const auto reaction = HitReaction::GetStatsForTest();
                        const auto bent = BodyBend::DrawnForTest() - show.bent;
                        LogInfo(std::format("showcase 맞은 반응 [{}]: 이펙트 {}, 핏자국 {}, 타격음 {}, 몸 밀림 {}(꺾어 그린 장 {}), 밀지 않음 {}, 엔진이 낸 타격 {}, 무기로 직접 때린 스킬 타격 {}, 막힘 {}, 움찔 {}, 비명 {}.", show.scene,
                            impact.marks - was.marks, impact.blood - was.blood, impact.sounds - was.sounds, impact.jolts - was.jolts, bent, impact.held - was.held,
                            impact.byEngine - was.byEngine, impact.landed - was.landed, impact.blocked - was.blocked, reaction.flinches + reaction.heavyStuns - show.reactions.flinches - show.reactions.heavyStuns, reaction.cries - show.reactions.cries));
                        // 밀었다고 세기만 하고 화면의 몸은 굳어 있던 적이 있다(2026-12-31).
                        if (show.lively && impact.jolts > was.jolts && bent < 3) ShowcaseFailed(std::format("{}: 맞은 몸이 꺾이지 않음", show.scene));
                    }
                    show.bent = BodyBend::DrawnForTest();
                    show.wounds.clear();
                    show.scene = name;
                    show.impacts = impact;
                    show.reactions = HitReaction::GetStatsForTest();
                    ++show.shown;
                    LogInfo(std::format("showcase {}/{}: {}", show.shown, show.scenes, name));
                    if (!ModState::AllowsGameplay()) ShowcaseFailed(std::format("{}: 모드가 꺼져 있음({})", name, ModState::Get()->reason));
                    RE::SendHUDMessage::ShowHUDMessage(name.c_str());
                });
            }

            void View(bool first)
            {
                Custom([first](RE::PlayerCharacter*) {
                    if (auto* camera = RE::PlayerCamera::GetSingleton()) (void)(first ? camera->ForceFirstPerson() : camera->ForceThirdPerson());
                });
                Wait(1.0f);
            }

            void Arm(RE::FormID right, RE::FormID left)
            {
                list.push_back({ .kind = K::UnequipLeft });
                list.push_back({ .kind = K::EquipRight, .form = right });
                if (left != 0) list.push_back({ .kind = K::EquipLeft, .form = left });
                Wait(1.2f);
                Draw();
            }

            void Draw()
            {
                list.push_back({ .kind = K::Draw });
                Wait(1.8f);
            }

            [[nodiscard]] static RE::NiPointer<RE::Actor> NearFoe()
            {
                return g_melee.targets.size() > g_showcase.crowdFrom ? g_melee.targets.back().get() : RE::NiPointer<RE::Actor>{};
            }

            // 적을 볼 방향의 바닥에 세운다.
            static RE::NiPoint3 StandAt(RE::PlayerCharacter* p, RE::Actor* actor, float reach)
            {
                const auto from = p->GetPosition();
                auto at = SpellsPointAtYaw(from, g_showcase.yaw, reach, 0.0f, 120.0f);
                const float ground = ProjectileRuntime::GroundZ(p, at);
                at.z = (std::isfinite(ground) ? ground : from.z) + 8.0f;
                actor->SetPosition(at, true);
                return at;
            }

            // 회전이 닿는 앞자리에 적대인 적 하나를 세운다.
            void Enemy(Foe foe)
            {
                Custom([foe](RE::PlayerCharacter* p) {
                    // 센 한 방에 생명이 바닥나면 Acheron이 플레이어를 쓰러뜨리고 싸움을 멈춰 적이 적대가 아니게 된다.
                    g_showcase.godModeBefore = RE::PlayerCharacter::IsGodMode();
                    SetPlayerGodModeFlag(true);
                    g_showcase.crowdFrom = g_melee.targets.size();
                    const auto handle = SpawnNpcInFrontOfPlayer(p, kGemsTargetNpcId, kReach, 0.0f, 5000.0f, foe != Foe::Neutral);
                    const auto actor = handle.get();
                    if (!actor) return;
                    g_melee.targets.push_back(handle);
                    if (foe == Foe::Neutral) return actor->AsActorValueOwner()->SetActorValue(RE::ActorValue::kAggression, 0.0f);
                    g_showcase.fighter = handle;  // 적대가 되기 전에 AI를 다시 끄지 않게 한다
                });
                Wait(1.0f);
                // 회전은 적대인 적만 때린다.
                constexpr auto hostile = [] {
                    const auto actor = NearFoe();
                    return !actor || actor->IsHostileToActor(RE::PlayerCharacter::GetSingleton());
                };
                for (int i = 0; i < 3 && foe != Foe::Neutral; ++i) {
                    list.push_back({ .kind = K::Custom, .run = [](RE::PlayerCharacter* p) { MakeProbeTargetsHostile(p, { g_melee.targets.back() }); }, .skipIf = hostile });
                    list.push_back({ .kind = K::Wait, .value = 0.5f, .skipIf = hostile });
                }
                Custom([foe](RE::PlayerCharacter* p) {
                    const auto actor = NearFoe();
                    if (!actor) return;
                    if (foe != Foe::Fights) {
                        g_showcase.fighter = {};
                        actor->EnableAI(false);
                        const auto from = p->GetPosition();
                        const float body = actor->GetPosition().GetDistance(from) - ProjectileGeometry::DistanceToBody(from, actor.get());
                        g_showcase.pinned = actor->GetHandle();
                        g_showcase.pinnedAt = StandAt(p, actor.get(), foe == Foe::Edge ? kSpinRadius + body * 0.5f : kReach);
                    }
                    actor->AsActorValueOwner()->SetActorValue(RE::ActorValue::kHealRate, 0.0f);
                    RestorePlayerVitals(p, true, true);
                });
                Wait(0.6f);
            }

            void Dismiss()
            {
                Custom([](RE::PlayerCharacter*) {
                    if (const auto god = std::exchange(g_showcase.godModeBefore, std::nullopt)) SetPlayerGodModeFlag(*god);
                    g_showcase.pinned = {};
                    g_showcase.pinnedLife = 0.0f;
                    g_showcase.facing.reset();
                    if (!NearFoe()) return;
                    g_showcase.fighter = {};
                    QueueTestActorDelete(g_melee.targets.back());
                    g_melee.targets.pop_back();
                });
                Wait(0.6f);
            }
        };

#include "AutoTestGear.inl"
#include "AutoTestGems.inl"
#include "AutoTestCoc.inl"

        std::vector<MeleeProbeAction> BuildShowcaseActions()
        {
            using K = MeleeProbeAction::Kind;
            using Act = std::function<void(RE::PlayerCharacter*)>;
            using Core::SoundCue;
            constexpr std::uint8_t kCycloneSlot = 7;
            if (g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Gear) return BuildGearActions();
            if (g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Tree) return BuildTreeActions();
            if (g_cfg.UsesGemScenes()) return BuildGemSceneActions();
            if (g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Coc) return BuildCocActions();
            ShowcaseScript script;
            auto& list = script.list;
            const auto custom = [&](Act fn) { script.Custom(std::move(fn)); };
            const auto wait = [&](float sec, Act each = {}) { script.Wait(sec, std::move(each)); };
            const auto title = [&](std::string name) { script.Title(std::move(name)); };
            const auto scene = [&](std::string name, float sec, Act start, Act each = {}) {
                title(std::move(name));
                wait(0.4f);
                custom(std::move(start));
                wait(sec, std::move(each));
            };
            const auto none = [](RE::PlayerCharacter*) {};
            const auto view = [&](bool first) { script.View(first); };
            const auto hour = [&](float value) {
                custom([value](RE::PlayerCharacter*) {
                    if (auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->gameHour) calendar->gameHour->value = value;
                });
                wait(2.0f);
            };
            const auto chest = [](RE::PlayerCharacter* p) {
                return p->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ModelEffects::ChestHeight(*p) };
            };

            const auto cast = [&](const char* name, const char* gemId, float sec) {
                scene(name, sec, [gemId](RE::PlayerCharacter*) {
                    auto& show = g_showcase;
                    show.cast = false;
                    show.casts = ProxySpellRuntime::HandCastCount();
                    show.clearHands = show.equipHand = show.drawHand = GemsRetry(5);
                    SetShowcaseGem(0, gemId);
                    ProxySpellRuntime::SyncProxySpellsFromState();
                }, [gemId](RE::PlayerCharacter* p) { PumpShowcaseCast(p, gemId); });
                custom([name](RE::PlayerCharacter*) {
                    if (ProxySpellRuntime::HandCastCount() == g_showcase.casts) ShowcaseFailed(std::format("{} 시전 안 됨", name));
                });
            };
            const auto fireBurst = [](RE::PlayerCharacter* p) {
                constexpr float kFireball = 170.0f;
                const auto at = ShowcaseSpot(p, kShowcaseAhead, 0.0f, 80.0f);
                SkillExecution::SpawnAreaVfx(at, FormIds::kVfxFireBurst, kFireball);
                ProjectileRuntime::DrawLinger(Core::LingerKind::Fireball, at, kFireball);
            };
            const auto ashBurst = [](RE::PlayerCharacter* p) {
                constexpr float kAsh = 120.0f;
                const auto at = ShowcaseSpot(p, kShowcaseAhead);
                SkillExecution::SpawnAreaVfx(at, FormIds::kVfxFireBurst, kAsh);
                ProjectileRuntime::DrawLinger(Core::LingerKind::HeraldAsh, at, kAsh);
            };
            const auto thunder = [](RE::PlayerCharacter* p) { ProjectileRuntime::DrawSkyBolt(ShowcaseSpot(p, kShowcaseAhead), 100.0f); };
            const auto poison = [](RE::PlayerCharacter* p) { ProjectileRuntime::DrawPoisonBurst(ShowcaseSpot(p, kShowcaseAhead, 0.0f, 80.0f), 100.0f); };
            using Foe = ShowcaseScript::Foe;
            const auto enemy = [&](Foe foe) { script.Enemy(foe); };
            const auto dismiss = [&] { script.Dismiss(); };
            const auto cyclone = [&](const char* name, bool foe = true) {
                title(name);
                if (foe) enemy(Foe::Near);
                custom([](RE::PlayerCharacter* p) {
                    const auto before = CycloneRuntime::GetTelemetry();
                    g_showcase.spins = before.areaHitTicks;
                    g_showcase.spinHits = before.dealDamageHits;
                    g_showcase.poseFollowed = before.poseFollowed;
                    g_showcase.head = {};
                    g_showcase.spinFrom = p->GetPosition();
                    MeleeProbe::Begin(p);
                    g_melee.probing = true;
                });
                list.push_back({ .kind = K::Hold, .value = 2.6f, .right = true });
                wait(1.6f);
                custom([name, foe](RE::PlayerCharacter* p) {
                    constexpr float kStill = 40.0f;
                    const auto probed = std::exchange(g_melee.probing, false) ? MeleeProbe::End(p) : std::vector<MeleeProbe::Entry>{};
                    const auto now = CycloneRuntime::GetTelemetry();
                    const auto ticks = now.areaHitTicks - g_showcase.spins, hits = now.dealDamageHits - g_showcase.spinHits;
                    const float moved = p->GetPosition().GetDistance(g_showcase.spinFrom);
                    LogInfo(std::format("showcase {} 회전 타격 {}번, 적중 {}번, 움직인 거리 {:.0f}. 가슴에서 머리까지 {:.0f}~{:.0f}도(0.25초마다{}). 두 손 사이 {:.0f}~{:.0f}.", name, ticks,
                        hits, moved, g_showcase.head.low, g_showcase.head.high, g_showcase.head.trace, g_showcase.head.handsNear, g_showcase.head.handsFar));
                    if (ticks == 0) ShowcaseFailed(std::format("{} 돌지 않음 ({})", name, DescribeCycloneBlockers(p)));
                    else if (foe && hits == 0) ShowcaseFailed(std::format("{}: 앞의 적을 {}번 돌아 한 번도 맞히지 못함", name, ticks));
                    if (ticks != 0 && now.poseFollowed == g_showcase.poseFollowed) ShowcaseFailed(std::format("{}: 자세 클립이 회전을 따라가지 않음", name));
                    if (moved > kStill) {
                        ShowcaseFailed(std::format("{}: 이동 키를 누르지 않았는데 {:.0f} 움직임", name, moved));
                        for (const auto& e : probed) {
                            if (e.kind == "offer" || e.kind == "move") LogInfo(std::format("showcase {} {:.0f}ms {}: {}", name, e.ms, e.kind, e.text));
                        }
                    }
                });
                if (foe) dismiss();
            };
            // 지구력이 0이어도 바로 돌아야 한다(결정 540). 매지카까지 없으면 돌지 않고 일반 공격이 나간다(결정 97).
            const auto exhausted = [&](const char* name, bool magicka) {
                title(name);
                if (!magicka) enemy(Foe::Near);
                custom([magicka](RE::PlayerCharacter* p) {
                    auto& show = g_showcase;
                    show.drainStamina = true;
                    show.drainMagicka = magicka;
                    auto* values = p->AsActorValueOwner();
                    show.staminaRateTaken = values->GetActorValue(RE::ActorValue::kStaminaRate);
                    values->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kStaminaRate, -show.staminaRateTaken);
                });
                wait(0.5f);
                custom([](RE::PlayerCharacter*) {
                    const auto before = CycloneRuntime::GetTelemetry();
                    g_showcase.spins = before.areaHitTicks;
                    g_showcase.spinHits = before.dealDamageHits;
                    g_showcase.spinWaived = before.staminaWaived;
                });
                list.push_back({ .kind = K::Hold, .value = 2.6f, .right = true });
                wait(1.6f);
                custom([name, magicka](RE::PlayerCharacter* p) {
                    constexpr std::uint64_t kPrompt = 4;  // 한손 검은 2.6초에 5번 돈다. 엔진이 버튼을 다시 치는 2초 뒤에야 시작하면 1번뿐이다.
                    auto& show = g_showcase;
                    const auto now = CycloneRuntime::GetTelemetry();
                    const auto ticks = now.areaHitTicks - show.spins, waived = now.staminaWaived - show.spinWaived;
                    LogInfo(std::format("showcase {}: 회전 {}번, 적중 {}번, 막힐 강공격을 받은 수 {}, 지구력 {:.1f}, 매지카 {:.1f}.", name, ticks,
                        now.dealDamageHits - show.spinHits, waived, p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kStamina),
                        p->AsActorValueOwner()->GetActorValue(RE::ActorValue::kMagicka)));
                    if (magicka ? ticks != 0 || waived != 0 : ticks < kPrompt || waived == 0) {
                        ShowcaseFailed(std::format("{}: 회전 {}번, 막힐 강공격을 받은 수 {} ({})", name, ticks, waived, DescribeCycloneBlockers(p)));
                    }
                    show.drainStamina = show.drainMagicka = false;
                    p->AsActorValueOwner()->ModActorValue(RE::ACTOR_VALUE_MODIFIER::kTemporary, RE::ActorValue::kStaminaRate,
                        std::exchange(show.staminaRateTaken, 0.0f));
                });
                if (!magicka) dismiss();
            };
            // 짧게 누른 일반 공격은 회오리바람을 끼우지 않은 것과 같은 거리를 나아가야 한다(결정 537).
            const auto lightLunge = [&](const char* name) {
                title(name);
                for (const bool free : { true, false }) {
                    custom([](RE::PlayerCharacter* p) { p->SetPosition(g_showcase.home, true); });
                    wait(0.6f);
                    custom([free](RE::PlayerCharacter* p) {
                        CycloneRuntime::SetAutoTestLunge(free);
                        g_showcase.spinFrom = p->GetPosition();
                    });
                    list.push_back({ .kind = K::Tap, .right = true });
                    wait(2.5f);
                    custom([name, free](RE::PlayerCharacter* p) {
                        constexpr float kLunges = 40.0f;
                        const float moved = p->GetPosition().GetDistance(g_showcase.spinFrom);
                        if (free) {
                            g_showcase.freeLunge = moved;
                            if (moved < kLunges) ShowcaseFailed(std::format("{}: 붙들지 않아도 {:.0f}만 나아가 견줄 수 없음", name, moved));
                            return;
                        }
                        const float before = g_showcase.freeLunge;
                        LogInfo(std::format("showcase {}: 붙들지 않으면 {:.0f}, 붙들었다가 돌려주면 {:.0f} 나아감.", name, before, moved));
                        if (std::abs(moved - before) > std::max(20.0f, before * 0.2f)) ShowcaseFailed(std::format("{}: 나아간 거리 {:.0f} → {:.0f}", name, before, moved));
                    });
                }
            };
            // Acheron이 쓰러뜨린 동안에는 누르고 있어도 돌지 않아야 한다(결정 538). Acheron과 같은 자리에 같은 키워드를 붙인다.
            const auto defeated = [&](const char* name) {
                static constexpr auto keyword = [] {
                    auto* data = RE::TESDataHandler::GetSingleton();
                    return data ? data->LookupForm<RE::BGSKeyword>(0x801, "Acheron.esm") : nullptr;
                };
                title(name);
                custom([name](RE::PlayerCharacter* p) {
                    g_showcase.spins = CycloneRuntime::GetTelemetry().areaHitTicks;
                    auto* base = p->GetActorBase();
                    if (!keyword() || !base || !base->AddKeyword(keyword())) LogInfo(std::format("showcase {}: Acheron이 없어 건너뜀.", name));
                });
                list.push_back({ .kind = K::Hold, .value = 1.5f, .right = true });
                wait(1.5f);
                custom([name](RE::PlayerCharacter* p) {
                    auto* base = p->GetActorBase();
                    if (!keyword() || !base || !base->RemoveKeyword(keyword())) return;
                    const auto ticks = CycloneRuntime::GetTelemetry().areaHitTicks - g_showcase.spins;
                    LogInfo(std::format("showcase {}: 회전 타격 {}번.", name, ticks));
                    if (ticks != 0) ShowcaseFailed(std::format("{}: 쓰러진 동안 {}번 돎", name, ticks));
                });
            };
            // 누르고 있는 동안 비틀거리면 비틀거림이 끝나는 대로 다시 돌아야 한다(결정 547). 엔진은 누른 지 0.3초, 2.3초, 4.3초에 강공격을
            // 시도하고 거절된 시도도 센다. 2.1초에 비틀거리게 하면 2.3초의 시도가 거절된다. swap이면 그동안 오른손 무기를 그것으로 바꾼다.
            // 세기가 ChannelIgnoreStagger(0.5) 이하인 경직은 회전을 끊지 않아야 한다(결정 56).
            enum class After { Engine, Resumes, LetGo, KeepsOn };
            enum class Blow { Heavy, Light, Knock, None };
            const auto staggered = [&](const char* name, float strikeAt, float holdSec, After after, Blow blow = Blow::Heavy, RE::FormID swap = 0) {
                const auto watch = [strikeAt, blow, swap](RE::PlayerCharacter* p) {
                    auto& reel = g_showcase.reel;
                    const auto now = Clock::now();
                    if (!reel.struck) {
                        if (std::chrono::duration<float>(now - reel.pressed).count() < strikeAt) return;
                        static const REL::Relocation<void(RE::Actor*, float, RE::Actor*)> perform{ REL::ID(Addresses::kAePerformStaggerId) };
                        reel.struck = true;
                        auto* process = p->GetActorRuntimeData().currentProcess;
                        if (blow == Blow::Heavy || blow == Blow::Light) perform(p, blow == Blow::Heavy ? 0.85f : 0.3f, nullptr);
                        else if (blow == Blow::Knock && process) process->KnockExplosion(p, p->GetPosition(), 3.0f);
                        return;
                    }
                    const auto* state = p->AsActorState();
                    if (reel.weapon != state->GetWeaponState()) {
                        reel.weapon = state->GetWeaponState();
                        MeleeProbe::Mark(DescribeCycloneBlockers(p));
                    }
                    if (!CycloneRuntime::IsActive()) reel.stopped = true;
                    const bool flagged = blow == Blow::Knock ? state->GetKnockState() != RE::KNOCK_STATE_ENUM::kNormal || p->IsInRagdollState() : state->IsStaggered();
                    if ((flagged || blow == Blow::None) && reel.from == Clock::time_point{}) {
                        reel.from = now;
                        if (swap != 0) EquipMeleeWeapon(p, swap, true);
                        return;
                    }
                    if (reel.from == Clock::time_point{}) return;
                    if (reel.weapon != RE::WEAPON_STATE::kDrawn) reel.drawn = {};
                    else if (reel.drawn == Clock::time_point{}) reel.drawn = now;
                    if (!flagged && reel.flagEnd == Clock::time_point{}) reel.flagEnd = now;
                    if (!flagged && !p->IsStaggering() && reel.end == Clock::time_point{}) reel.end = now;
                    if (CycloneRuntime::IsActive() && reel.stopped && reel.spun == Clock::time_point{}) {
                        reel.spun = now;
                        reel.ticks = CycloneRuntime::GetTelemetry().areaHitTicks;
                    }
                };
                title(name);
                wait(0.4f);
                custom([after](RE::PlayerCharacter* p) {
                    MeleeProbe::Begin(p);
                    g_melee.probing = true;
                    CycloneRuntime::SetAutoTestResume(after == After::Engine);
                    const auto before = CycloneRuntime::GetTelemetry();
                    g_showcase.spins = before.resumed;
                    g_showcase.spinHits = before.staggersSwallowed;
                    g_showcase.reel = { .pressed = Clock::now() };
                });
                list.push_back({ .kind = K::Hold, .value = holdSec, .right = true, .run = watch });
                if (after != After::KeepsOn) wait(after == After::LetGo ? 3.0f : 1.6f, watch);  // 버튼을 떼면 회전은 끊기지 않아도 끝난다
                custom([name, after, swap, strikeAt](RE::PlayerCharacter* p) {
                    constexpr float kPrompt = 0.1f, kEngineLate = 1.0f;
                    constexpr std::uint64_t kKeepsSpinning = 2;
                    const auto probed = std::exchange(g_melee.probing, false) ? MeleeProbe::End(p) : std::vector<MeleeProbe::Entry>{};
                    CycloneRuntime::SetAutoTestResume(false);
                    const auto& reel = g_showcase.reel;
                    const auto since = [&](Clock::time_point at) { return at == Clock::time_point{} ? -1.0f : std::chrono::duration<float>(at - reel.pressed).count(); };
                    const auto now = CycloneRuntime::GetTelemetry();
                    const auto resumed = now.resumed - g_showcase.spins, ignored = now.staggersSwallowed - g_showcase.spinHits;
                    if (after == After::KeepsOn) {
                        LogInfo(std::format("showcase {}: 누른 뒤 {:.2f}초에 약하게 때림. 무시한 경직 {}, 회전이 끊김 {}, 비틀거림 {}.",
                            name, strikeAt, ignored, reel.stopped, reel.from != Clock::time_point{}));
                        if (ignored == 0 || reel.stopped || reel.from != Clock::time_point{}) ShowcaseFailed(std::format("{}: 약한 경직에 끊김", name));
                        return;
                    }
                    const bool spun = reel.spun != Clock::time_point{};
                    const auto ticks = spun ? now.areaHitTicks - reel.ticks : 0;
                    const float late = spun ? since(reel.spun) - std::max(since(reel.end), since(reel.drawn)) : -1.0f;
                    LogInfo(std::format("showcase {}: 누른 뒤 {:.2f}초에 끊겨 {:.2f}초에 표시가, {:.2f}초에 동작이 끝나고 {:.2f}초에 무기를 든 채 {:.2f}초에 다시 돎(늦음 {:.3f}초). 이어받은 수 {}, 그 뒤 회전 {}번.",
                        name, since(reel.from), since(reel.flagEnd), since(reel.end), since(reel.drawn), since(reel.spun), late, resumed, ticks));
                    if (reel.from == Clock::time_point{} || reel.end == Clock::time_point{}) return ShowcaseFailed(std::format("{}: 비틀거리지 않았거나 끝나지 않음", name));
                    if (after == After::Engine && (resumed != 0 || late < kEngineLate)) ShowcaseFailed(std::format("{}: {:.3f}초 만에 돌아 견줄 수 없음", name, late));
                    if (after == After::LetGo && (spun || resumed != 0)) ShowcaseFailed(std::format("{}: 버튼을 뗐는데 돎", name));
                    const auto* held = p->GetEquippedObject(false);
                    if (swap != 0 && (!held || held->GetFormID() != swap)) return ShowcaseFailed(std::format("{}: 무기가 바뀌지 않음", name));
                    if (after == After::Resumes && (!spun || std::abs(late) > kPrompt || resumed != 1 || ticks < kKeepsSpinning)) {
                        ShowcaseFailed(std::format("{}: {:.3f}초 늦게 돎, 이어받은 수 {}, 그 뒤 회전 {}번 ({})", name, late, resumed, ticks, DescribeCycloneBlockers(p)));
                        for (const auto& e : probed) {
                            if (e.kind != "move" && e.kind != "graph-out") LogInfo(std::format("showcase {} {:.0f}ms {}: {}", name, e.ms, e.kind, e.text));
                        }
                    }
                });
            };
            // 적 하나를 세우고 회전 타격 수와 한 번의 피해를 잰다. 쌍수는 한 바퀴에 두 번 때려야 한다(결정 535).
            const auto spinDamage = [&](const char* name, std::uint64_t weapons, Foe foe = Foe::Near) {
                title(name);
                enemy(foe);
                custom([foe](RE::PlayerCharacter* p) {
                    const auto actor = ShowcaseScript::NearFoe();
                    if (!actor) return;
                    if (foe == Foe::Fights) ShowcaseScript::StandAt(p, actor.get(), ShowcaseScript::kReach);  // 기다리는 동안 물러난 적은 제자리에서 도는 플레이어에게 닿지 않는다
                    CycloneRuntime::SetAutoTestLunge(foe == Foe::Lunges);
                    g_showcase.spinFrom = p->GetPosition();
                    MeleeProbe::Begin(p);
                    g_melee.probing = true;
                    CombatHooks::SetTestCritOverride(0);
                    const auto before = CycloneRuntime::GetTelemetry();
                    g_showcase.spins = before.areaHitTicks;
                    g_showcase.spinHits = before.dealDamageHits;
                    g_showcase.spinDealt = before.healthDealt;
                });
                list.push_back({ .kind = K::Hold, .value = 2.6f, .right = true });
                wait(1.2f);
                custom([name, weapons, foe](RE::PlayerCharacter* p) {
                    CombatHooks::SetTestCritOverride(-1);
                    CycloneRuntime::SetAutoTestLunge(false);
                    if (std::exchange(g_melee.probing, false)) {
                        for (const auto& e : MeleeProbe::End(p)) {
                            if (e.kind.starts_with("spin") || e.kind.starts_with("hit")) LogInfo(std::format("showcase {} {:.0f}ms {}: {}", name, e.ms, e.kind, e.text));
                        }
                    }
                    const auto now = CycloneRuntime::GetTelemetry();
                    const auto turns = now.areaHitTicks - g_showcase.spins, hits = now.dealDamageHits - g_showcase.spinHits;
                    const auto snap = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
                    const auto actor = ShowcaseScript::NearFoe();
                    if (!snap || !actor || !g_dataPack || !g_config) return ShowcaseFailed(std::format("{}: 준비 안 됨(적 {})", name, actor != nullptr));
                    if (foe == Foe::Lunges) {
                        return LogInfo(std::format("showcase {}: 회전 {}번에 적중 {}번, 움직인 거리 {:.0f}, 적까지 {:.0f}.", name, turns, hits,
                            p->GetPosition().GetDistance(g_showcase.spinFrom), actor->GetPosition().GetDistance(p->GetPosition())));
                    }
                    if (hits == 0) {
                        return ShowcaseFailed(std::format("{}: 회전 {}번에 적중 0번(적대 {}, 거리 {:.0f}, 높이 차 {:.0f})", name, turns, actor->IsHostileToActor(p),
                            actor->GetPosition().GetDistance(p->GetPosition()), actor->GetPositionZ() - p->GetPositionZ()));
                    }
                    if (const float center = actor->GetPosition().GetDistance(p->GetPosition()); foe == Foe::Edge && center <= ShowcaseScript::kSpinRadius) {
                        ShowcaseFailed(std::format("{}: 적의 중심이 {:.0f}이라 몸 판정을 견줄 수 없음", name, center));
                    }
                    const auto& stats = snap->slotStats[kCycloneSlot];
                    const double each = (now.healthDealt - g_showcase.spinDealt) / static_cast<double>(hits);
                    const double expected = Core::ConvertOffenseHit(stats.baseHitDamage.TotalAverage(), snap->exileLevel, *g_dataPack, *g_config) *
                        SkillExecution::GetDifficultyMultiplier(false);
                    LogInfo(std::format("showcase {}: 회전 {}번, 적중 {}번, 한 번에 생명 {:.2f}(계산 {:.2f}, PoE {:.2f}), 공격 속도 배율 {:.3f}.",
                        name, turns, hits, each, expected, stats.baseHitDamage.TotalAverage(), stats.attackSpeedMult));
                    if (!(each > 0.0) || each > expected * 1.02 || (foe != Foe::Fights && hits != turns * weapons)) ShowcaseFailed(std::format("{}: 회전 {}번에 적중 {}번, 생명 {:.2f}", name, turns, hits, each));
                });
                dismiss();
            };
            const auto wholeBody = [&](const char* name) {
                custom([](RE::PlayerCharacter*) { PullShowcaseCamera(true); });
                wait(0.6f);
                cyclone(name);
                custom([](RE::PlayerCharacter*) { PullShowcaseCamera(false); });
                wait(0.6f);
            };
            // 앞으로 달리면서 돈다. 디딘 발은 땅에 붙어 있어야 한다. 제자리 다리로 달리면 두 발이 몸과 함께 미끄러진다.
            const auto running = [&](const char* name) {
                title(name);
                custom([](RE::PlayerCharacter* p) {
                    if (!g_showcase.runYaw) {
                        g_showcase.runYaw = LongestShowcaseRunYaw(p);
                        ClearShowcaseGrass();
                    }
                    p->SetAngle({ 0.06f, 0.0f, *g_showcase.runYaw });
                    PullShowcaseCamera(true);
                });
                wait(0.6f);
                custom([](RE::PlayerCharacter* p) {
                    g_showcase.spins = CycloneRuntime::GetTelemetry().areaHitTicks;
                    g_showcase.head = {};
                    g_showcase.spinFrom = p->GetPosition();
                    RE::PlayerControls::GetSingleton()->data.autoMove = true;
                });
                list.push_back({ .kind = K::Hold, .value = 2.4f, .right = true });
                wait(1.8f);
                custom([name](RE::PlayerCharacter* p) {
                    constexpr float kFar = 200.0f;
                    RE::PlayerControls::GetSingleton()->data.autoMove = false;
                    const auto ticks = CycloneRuntime::GetTelemetry().areaHitTicks - g_showcase.spins;
                    const auto& steps = g_showcase.head;
                    const float moved = p->GetPosition().GetDistance(g_showcase.spinFrom);
                    LogInfo(std::format("showcase {}: 회전 타격 {}번, 처음 자리에서 {:.0f} 떨어져 시작해 나아간 거리 {:.0f}. 도는 동안 몸은 {:.0f}, 디딘 발은 {:.0f} 움직임.",
                        name, ticks, g_showcase.spinFrom.GetDistance(g_showcase.home), moved, steps.walked, steps.slid));
                    if (ticks == 0 || steps.walked < kFar) ShowcaseFailed(std::format("{}: 회전 {}번, 도는 동안 {:.0f} 나아감", name, ticks, steps.walked));
                    PullShowcaseCamera(false);
                });
                wait(0.6f);
            };
            const auto hold = [&](RE::FormID right, RE::FormID left) { script.Arm(right, left); };

            view(false);
            cast("화염구 (실제 시전)", "gem.Fireball", 6.0f);
            cast("서리 화살 (실제 시전)", "gem.FrostBolt", 7.0f);
            cast("서리 화살침 (실제 시전)", "gem.FrostDarts", 5.0f);
            cast("얼음 폭발 (실제 시전)", "gem.IceNova", 6.0f);
            cast("연쇄 번개 (실제 시전)", "gem.Arc", 4.0f);
            cast("전기불꽃 (실제 시전)", "gem.Spark", 4.0f);
            // 두 표적을 얼려 두고 터뜨린다. 앞의 것은 바로, 뒤의 것은 번져서 동결을 낸다.
            custom([](RE::PlayerCharacter*) {
                for (const auto& handle : g_melee.targets)
                    if (const auto target = handle.get()) AilmentRuntime::ForceFreezeForTest(target->GetFormID(), 30.0);
            });
            cast("돌발 (실제 시전)", "gem.Snap", 4.0f);
            custom([](RE::PlayerCharacter*) {
                const auto left = std::ranges::count_if(g_melee.targets, [](const auto& handle) {
                    const auto target = handle.get();
                    return target && AilmentRuntime::HasElementalAilment(target->GetFormID(), Core::AilmentKind::Freeze);
                });
                LogInfo(std::format("showcase: 돌발 뒤 얼어 있는 표적 {}/{}.", left, g_melee.targets.size()));
                if (g_melee.targets.empty() || static_cast<std::size_t>(left) == g_melee.targets.size()) ShowcaseFailed("돌발이 동결을 소모하지 않음");
            });

            scene("재의 전령 폭발, 반경 120", 3.4f, ashBurst);
            scene("얼음의 전령 폭발, 반경 160", 3.2f, [](RE::PlayerCharacter* p) {
                const auto at = ShowcaseSpot(p, kShowcaseAhead);
                SkillExecution::SpawnAreaVfx(at, FormIds::kVfxIceNova, 160.0f);
                ProjectileRuntime::DrawLinger(Core::LingerKind::HeraldIce, at, 160.0f);
            });
            scene("천둥의 전령 번개, 반경 100", 2.2f, thunder);
            scene("독 폭발, 반경 100", 2.2f, poison);
            scene("폭풍 소환사 화살의 충전과 번개", 5.2f, none, [](RE::PlayerCharacter* p) {
                constexpr std::uint64_t kArrow = 0xF0000001;
                constexpr double kWait = 2.6;
                const double left = kWait - (ShowcaseSceneSec() - 0.4);
                if (left > 0.0) {
                    g_showcase.cast = false;
                    ProjectileRuntime::DrawStormCharge(kArrow, ShowcaseSpot(p, kShowcaseAhead, 60.0f, 40.0f), { kWait, left });
                } else if (!std::exchange(g_showcase.cast, true)) {
                    constexpr float kRadius = 200.0f;
                    ProjectileRuntime::EndStormCharge(kArrow);
                    const auto at = ShowcaseSpot(p, kShowcaseAhead, 60.0f);
                    ProjectileRuntime::DrawSkyBolt(at, kRadius);
                    ProjectileRuntime::DrawLinger(Core::LingerKind::Storm, at, kRadius);
                }
            });
            scene("여진, 반경 140", 4.0f, [](RE::PlayerCharacter* p) {
                const auto at = ShowcaseSpot(p, 260.0f);
                SkillExecution::SpawnHarmlessVfx(at, FormIds::kVfxSlamBurst);
                ProjectileRuntime::DrawLinger(Core::LingerKind::Slam, at, 140.0f);
                CameraShake::Play(Core::ShakeKind::Aftershock, at);
            });

            constexpr std::array kLying{ ModelEffects::kRemnantFire, ModelEffects::kRemnantCold, ModelEffects::kRemnantLightning };
            constexpr std::array kTaken{ ModelEffects::kSnapFire, ModelEffects::kSnapCold, ModelEffects::kSnapLightning };
            const auto remnants = [=](RE::PlayerCharacter* p) {
                for (std::size_t i = 0; i < kLying.size(); ++i)
                    ModelEffects::Hold(ModelEffects::Owner::Remnant, 0xF0000010 + i, kLying[i], ShowcaseSpot(p, 260.0f, (static_cast<float>(i) - 1.0f) * 110.0f), 1.0f);
            };
            scene("주입 잔류물 셋 (화염, 냉기, 번개)", 3.0f, none, remnants);
            // 실제 경로로 떨어뜨려 생기고 줍는 소리까지 낸다. 발밑에 떨어뜨리면 바로 줍는다.
            // 잇달아 낼 때는 앞의 소리가 끝나기 전에 다음 것이 나서 겹치는 소리를 들려준다.
            for (const auto& [kind, element] : { std::pair{ Core::InfusionKind::Fire, "화염" }, std::pair{ Core::InfusionKind::Cold, "냉기" },
                     std::pair{ Core::InfusionKind::Lightning, "번개" } }) {
                for (const bool taken : { false, true }) {
                    for (const auto& [pace, gap] : { std::pair{ "하나씩", 2.6f }, std::pair{ "셋을 잇달아", 0.3f } }) {
                        const auto name = std::format("{} 주입 잔류물 {}: {}", element, taken ? "줍기" : "생기기", pace);
                        title(name);
                        wait(0.4f);
                        for (int i = 0; i < 3; ++i) {
                            custom([kind, taken, i](RE::PlayerCharacter* p) {
                                InfusionRuntime::LeaveRemnants(kind, 1, taken ? p->GetPosition() : ShowcaseSpot(p, 260.0f, (static_cast<float>(i) - 1.0f) * 110.0f),
                                    CombatHooks::CombatGeneration());
                            });
                            wait(gap);
                        }
                        wait(2.4f);
                        custom([name, kind, taken](RE::PlayerCharacter*) {
                            const auto held = InfusionRuntime::Counts()[Core::Index(kind)];
                            if (held != (taken ? 3 : 0)) ShowcaseFailed(std::format("{}: 주입 {}개", name, held));
                            InfusionRuntime::Reset();
                        });
                    }
                }
            }
            scene("돌발 셋 (화염, 냉기, 번개), 반경 150", 3.0f, [=](RE::PlayerCharacter* p) {
                constexpr std::array kLights{ FormIds::kVfxFireBurst, FormIds::kVfxIceNova, FormIds::kVfxShockNova };
                for (std::size_t i = 0; i < kTaken.size(); ++i) {
                    const auto at = ShowcaseSpot(p, 420.0f, (static_cast<float>(i) - 1.0f) * 330.0f);
                    ModelEffects::Play(kTaken[i], at, 1.5f, 1.3f);
                    SkillExecution::SpawnHarmlessVfx(at, kLights[i], {}, 0.2f, 1.15f);
                }
            });
            scene("점화 지대와 냉각 지대, 반경 150", 3.5f, none, [](RE::PlayerCharacter* p) {
                ModelEffects::Hold(ModelEffects::Owner::Ground, 0xF0000020, ModelEffects::kGroundIgnited, ShowcaseSpot(p, 340.0f, -170.0f), 1.5f);
                ModelEffects::Hold(ModelEffects::Owner::Ground, 0xF0000021, ModelEffects::kGroundChilled, ShowcaseSpot(p, 340.0f, 170.0f), 1.5f);
            });
            scene("주입된 불꽃, 번개 구체, 박힌 다트", 3.0f, none, [](RE::PlayerCharacter* p) {
                constexpr std::array kModels{ ModelEffects::kInfusedSpark, ModelEffects::kInfusedBall, ModelEffects::kLodgedDart };
                for (std::size_t i = 0; i < kModels.size(); ++i)
                    ModelEffects::Hold(ModelEffects::Owner::Projectile, 0xF0000030 + i, kModels[i], ShowcaseSpot(p, 260.0f, (static_cast<float>(i) - 1.0f) * 120.0f, 80.0f), 1.0f);
            });
            scene("화살비 한 발과 우박 한 발", 3.0f, [](RE::PlayerCharacter* p) {
                const auto forward = ShowcaseSpot(p, 100.0f) - ShowcaseSpot(p, 0.0f);
                ModelEffects::Play(ModelEffects::kArrowRain, ShowcaseSpot(p, 360.0f, -120.0f), 1.0f, 2.05f, forward);
                ModelEffects::Play(ModelEffects::kHailstorm, ShowcaseSpot(p, 360.0f, 120.0f), 1.0f, 2.4f, forward);
            });

            constexpr std::array kAuraNames{ "은빛", "푸른빛", "냉기", "화염", "번개", "초록", "역병", "금빛", "원소", "핏빛" };
            static_assert(kAuraNames.size() == static_cast<std::size_t>(Core::AuraTint::Count));
            for (std::size_t i = 0; i < kAuraNames.size(); ++i) {
                scene(std::format("정신력 젬을 켤 때: {}", kAuraNames[i]), 1.5f, [=](RE::PlayerCharacter* p) {
                    ModelEffects::PlayOnPlayer(ModelEffects::kAuraOn[i], 0.0f, p->GetScale(), Core::kAuraOnSec);
                    SoundEffects::Play(Core::AuraCue(static_cast<Core::AuraTint>(i)), chest(p));
                });
            }
            scene("메타 발동", 1.2f, [=](RE::PlayerCharacter* p) {
                ModelEffects::PlayOnPlayer(ModelEffects::kMetaFlash, ModelEffects::ChestHeight(*p), p->GetScale(), Core::kMetaFlashSec);
                SoundEffects::Play(SoundCue::MetaTrigger, chest(p));
            });
            const auto shards = [](RE::PlayerCharacter* p, ModelEffects::Owner owner, const char* model, int sets) {
                for (int n = 0; n < sets; ++n) {
                    const auto& place = Core::kShardPlaces[static_cast<std::size_t>(n)];
                    ModelEffects::Hold(owner, 0xF0000040 + n, model, p->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, place.lift * p->GetScale() },
                        place.scale * p->GetScale(), place.yaw);
                }
            };
            scene("철의 수호: 도는 파편", 2.6f, none, [=](RE::PlayerCharacter* p) {
                shards(p, ModelEffects::Owner::IronWard, ModelEffects::kIronShards, Core::kShardSets);
            });
            scene("철의 수호: 방출, 반경 600", 2.6f, [=](RE::PlayerCharacter* p) {
                ModelEffects::Play(ModelEffects::kIronNova, p->GetPosition(), 6.0f, Core::kIronNovaSec);
                SoundEffects::Play(SoundCue::IronNova, chest(p));
            });
            scene("극지 갑옷: 도는 얼음과 되받아치기", 2.6f, [=](RE::PlayerCharacter* p) {
                ModelEffects::PlayOnPlayer(ModelEffects::kArcticBurst, ModelEffects::ChestHeight(*p), p->GetScale(), Core::kArcticBurstSec,
                    ShowcaseSpot(p, 200.0f) - p->GetPosition());
                SoundEffects::Play(SoundCue::ArcticShield, chest(p));
            }, [=](RE::PlayerCharacter* p) { shards(p, ModelEffects::Owner::ArcticArmour, ModelEffects::kArcticShards, 1); });
            scene("주기 회복", 1.8f, [=](RE::PlayerCharacter* p) {
                ModelEffects::PlayOnPlayer(ModelEffects::kRenewal, 0.0f, p->GetScale(), Core::kRenewalSec);
                SoundEffects::Play(SoundCue::TimeOfNeed, chest(p));
            });

            constexpr RE::FormID kIronWarhammerId = 0x00013981;  // IronWarhammer
            // 프렌지가 켜져 있으면 대검을 들었을 때만 양보해야 한다(결정 527).
            const auto yields = [&](const char* name, bool greatsword) {
                custom([=](RE::PlayerCharacter* p) {
                    auto* data = RE::TESDataHandler::GetSingleton();
                    auto* effect = data ? data->LookupForm<RE::EffectSetting>(kFrenzyEffectLocalId, kFrenzyPlugin) : nullptr;
                    auto* target = p->AsMagicTarget();
                    const bool frenzy = effect && target && target->HasMagicEffect(effect);
                    CycloneRuntime::ForceRefreshYieldCheckOnMainThread(p);
                    const bool yielding = CycloneRuntime::IsYieldingToFrenzy();
                    LogInfo(std::format("showcase {}: 프렌지 {}, 양보 {}.", name, frenzy, yielding));
                    if (g_config && yielding != (g_config->yieldToFrenzy && frenzy && greatsword)) ShowcaseFailed(std::format("{} 양보 판정", name));
                });
            };
            if (g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Cyclone) {
                list.clear();
                g_showcase.scenes = 0;
                view(false);
            }
            custom([](RE::PlayerCharacter*) { SetShowcaseGem(kCycloneSlot, "gem.Cyclone"); });
            hold(kIronSwordId, 0);
            yields("한손 검", false);
            // 중독 둘을 지닌 적을 죽였을 때 둘 다 가까운 적 셋에게만 옮는지 본다(역병의 전령 1레벨, 결정 534). 무기를 들어야 켜진다.
            custom([](RE::PlayerCharacter* p) {
                SetShowcaseGem(0, "gem.HeraldOfPlague");
                SaveLoad::UpdateState([](PersistentState& st) { st.activeAuraMask = 1; });
                SaveLoad::SyncStateToStatEngine();
                (void)SaveLoad::RebuildStatSnapshot();
                g_showcase.crowdFrom = g_melee.targets.size();
                for (const auto& [forward, side] : kPlagueCrowd) {
                    const auto handle = SpawnNpcInFrontOfPlayer(p, kGemsTargetNpcId, kShowcaseAhead + forward, side, 5000.0f, false);
                    if (const auto actor = handle.get()) {
                        actor->EnableAI(false);
                        g_melee.targets.push_back(handle);
                    }
                }
            });
            wait(1.5f);
            // 3D가 올라오기 전에 AI를 끈 적은 그사이 걸어 나간다. 올라온 뒤 제자리로 옮긴다. 번지는 효과는 적대인 적만 고른다.
            custom([](RE::PlayerCharacter* p) {
                for (std::size_t i = 0; i < kPlagueCrowd.size() && g_showcase.crowdFrom + i < g_melee.targets.size(); ++i) {
                    const auto [forward, side] = kPlagueCrowd[i];
                    const auto actor = g_melee.targets[g_showcase.crowdFrom + i].get();
                    if (!actor) continue;
                    actor->SetPosition(ShowcaseSpot(p, kShowcaseAhead + forward, side, 8.0f), true);
                    if (!actor->IsHostileToActor(p)) actor->StartCombat(p);
                }
            });
            wait(0.4f);
            scene("역병의 전령: 중독 둘이 가까운 셋에게", 2.4f, [](RE::PlayerCharacter* p) {
                std::vector<RE::NiPointer<RE::Actor>> crowd;
                for (const auto& handle : std::span(g_melee.targets).subspan(g_showcase.crowdFrom)) {
                    if (auto actor = handle.get()) crowd.push_back(std::move(actor));
                }
                const auto stats = g_statEngine ? g_statEngine->GetSnapshot() : nullptr;
                if (crowd.size() != 5 || !stats || !stats->poe2HeraldPlagueActive)
                    return ShowcaseFailed(std::format("역병의 전령 준비: 적 {}명, 켜짐 {}", crowd.size(), stats && stats->poe2HeraldPlagueActive));
                const auto victim = crowd.front();
                if (!AilmentRuntime::ApplyBowPoison(victim.get(), 30.0, 5.0, *stats) || !AilmentRuntime::ApplyBowPoison(victim.get(), 20.0, 5.0, *stats))
                    return ShowcaseFailed("역병의 전령: 중독을 걸지 못함");
                NativeAttackRuntime::NoteWeaponHit(victim.get(), 40.0, 1.0, 40.0, 0, {}, 0, BowCombatRuntime::Epoch(), false, false, 40.0);
                if (const auto effects = NativeAttackRuntime::PrepareKillEffects(victim.get())) effects();
                crowd.erase(crowd.begin());
                const auto away = [&](const auto& actor) { return actor->GetPosition().GetDistance(victim->GetPosition()); };
                std::ranges::sort(crowd, {}, away);
                std::string found;
                bool right = true;
                for (std::size_t i = 0; i < crowd.size(); ++i) {
                    const auto count = AilmentRuntime::CapturePoisonsForSpread(crowd[i].get()).size();
                    found += std::format(" {:.0f}:{}", away(crowd[i]), count);
                    right = right && count == (i < 3 ? 2u : 0u);
                }
                LogInfo(std::format("showcase: 역병의 전령이 옮긴 중독 수(거리:수){}. 적대 {}/4.", found,
                    std::ranges::count_if(crowd, [&](const auto& actor) { return actor->IsHostileToActor(p); })));
                if (!right) ShowcaseFailed("역병의 전령: 가까운 셋에게 둘씩 옮지 않음");
            });
            custom([](RE::PlayerCharacter*) {
                while (g_melee.targets.size() > g_showcase.crowdFrom) {
                    QueueTestActorDelete(g_melee.targets.back());
                    g_melee.targets.pop_back();
                }
                SaveLoad::UpdateState([](PersistentState& st) {
                    st.activeAuraMask = 0;
                    st.slots[0] = {};
                });
                SaveLoad::SyncStateToStatEngine();
            });
            wait(0.6f);
            cyclone("회오리바람: 한손 검");
            wholeBody("회오리바람: 한손 검, 온몸");
            custom([](RE::PlayerCharacter*) {
                g_showcase.plainHead = g_showcase.head;
                constexpr float kOneHilt = 16.0f;  // 자세의 값은 14다. 왼손이 자루 끝을 벗어나 떠 있던 폼은 16~18이었다
                if (g_showcase.head.handsFar > kOneHilt) ShowcaseFailed(std::format("한손 검: 두 손이 {:.0f}까지 벌어져 왼손이 자루를 쥐지 않음", g_showcase.head.handsFar));
            });
            running("회오리바람: 한손 검으로 달리며");
            spinDamage("회오리바람: 한손 검의 피해", 1);
            spinDamage("회오리바람: 돌진을 붙들지 않을 때의 피해", 1, Foe::Lunges);
            spinDamage("회오리바람: 몸만 닿는 적의 피해", 1, Foe::Edge);
            spinDamage("회오리바람: 싸우는 적의 피해", 1, Foe::Fights);
            lightLunge("회오리바람: 짧게 누른 일반 공격");
            defeated("회오리바람: 쓰러진 동안");
            staggered("회오리바람: 비틀거린 뒤, 엔진을 기다릴 때", 2.1f, 5.0f, After::Engine);
            staggered("회오리바람: 비틀거린 뒤", 2.1f, 5.0f, After::Resumes);
            staggered("회오리바람: 돌기 전에 비틀거린 뒤", 0.1f, 4.0f, After::Resumes);
            staggered("회오리바람: 비틀거리는 동안 뗐을 때", 2.1f, 2.2f, After::LetGo);
            staggered("회오리바람: 넘어진 뒤", 1.0f, 12.0f, After::Resumes, Blow::Knock);
            staggered("회오리바람: 비틀거리는 동안 무기를 바꾼 뒤", 2.1f, 5.0f, After::Resumes, Blow::Heavy, kIronWarAxeId);
            hold(kIronSwordId, 0);
            staggered("회오리바람: 도는 동안 무기를 바꾼 뒤", 2.1f, 5.0f, After::Resumes, Blow::None, kIronWarAxeId);
            hold(kIronSwordId, 0);
            staggered("회오리바람: 약한 경직", 1.2f, 3.0f, After::KeepsOn, Blow::Light);
            exhausted("회오리바람: 지구력이 0일 때", false);
            exhausted("회오리바람: 지구력도 매지카도 없을 때", true);
            // True Directional Movement가 회전 중에 머리를 돌리지 못하는지 본다. 막지 않은 회전은 견주려고 기록만 한다.
            custom([](RE::PlayerCharacter* p) { LookAtShowcaseTarget(p, true); });
            wait(1.2f);
            custom([](RE::PlayerCharacter* p) {
                LogInfo(std::format("showcase 표적을 보며 서 있을 때 가슴에서 머리까지 {:.0f}도.", HeadYawFromChest(p).value_or(0.0f)));
            });
            cyclone("회오리바람: 표적을 볼 때", false);  // 가까운 적은 머리가 볼 방향을 바꾼다
            custom([](RE::PlayerCharacter*) {
                constexpr float kSame = 4.0f;
                const auto& [head, plain] = std::tie(g_showcase.head, g_showcase.plainHead);
                if (std::abs(head.low - plain.low) > kSame || std::abs(head.high - plain.high) > kSame) {
                    ShowcaseFailed("회전 중에 머리가 표적을 따라 돎");
                }
                g_showcase.letHeadTrack = true;
            });
            cyclone("회오리바람: 머리 추적을 막지 않을 때", false);
            custom([](RE::PlayerCharacter* p) {
                g_showcase.letHeadTrack = false;
                LookAtShowcaseTarget(p, false);
            });
            // 왼손에 든 것이 있으면 자루를 쥐는 자세가 아니라 왼팔을 벌리는 자세가 나와야 한다. 겹치면 방패가 칼을 뚫는다.
            hold(kIronSwordId, kIronShieldId);
            wholeBody("회오리바람: 한손 검과 방패, 온몸");
            custom([](RE::PlayerCharacter* p) {
                constexpr float kClear = 40.0f;
                const auto* left = p->GetEquippedObject(true);
                if (!left || !left->IsArmor()) ShowcaseFailed("방패를 들지 못함");
                else if (g_showcase.head.handsNear < kClear) ShowcaseFailed(std::format("한손 검과 방패: 두 손이 {:.0f}까지 가까워짐", g_showcase.head.handsNear));
            });
            hold(kIronSwordId, kIronWarAxeId);
            yields("쌍수", false);
            cyclone("회오리바람: 쌍수");
            wholeBody("회오리바람: 쌍수, 온몸");
            running("회오리바람: 쌍수로 달리며");
            spinDamage("회오리바람: 쌍수의 피해", 2);
            hold(kIronGreatswordId, 0);
            yields("대검", true);
            custom([](RE::PlayerCharacter* p) { TakeShowcaseFrenzy(p); });
            wait(3.0f);  // 프렌지의 스크립트가 붉은 칼을 떼는 시간
            yields("대검, 프렌지 없이", true);
            cyclone("회오리바람: 대검");
            wholeBody("회오리바람: 대검, 온몸");
            running("회오리바람: 대검으로 달리며");
            // 무기의 원소 피해가 정하는 궤적. 시험에는 원소가 붙은 무기가 없어 원소만 정해 준다.
            for (const auto& [name, element] : { std::pair{ "회오리바람: 화염 궤적", Core::DamageType::Fire },
                     std::pair{ "회오리바람: 냉기 궤적", Core::DamageType::Cold }, std::pair{ "회오리바람: 번개 궤적", Core::DamageType::Lightning } }) {
                custom([element](RE::PlayerCharacter*) { CycloneRuntime::SetAutoTestElement(element); });
                wholeBody(name);
            }
            custom([](RE::PlayerCharacter*) { CycloneRuntime::SetAutoTestElement(std::nullopt); });
            custom([](RE::PlayerCharacter*) { ReturnShowcaseFrenzy(); });
            wait(1.0f);
            hold(kIronWarhammerId, 0);
            yields("양손 망치", false);
            cyclone("회오리바람: 양손 망치");
            wholeBody("회오리바람: 양손 망치, 온몸");
            running("회오리바람: 양손 망치로 달리며");
            if (g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Cyclone) return list;

            const auto shoot = [&](const char* name, const char* gemId, RE::FormID weaponId, RE::FormID ammoId, float draw, bool rain = true) {
                custom([=](RE::PlayerCharacter*) { SetShowcaseGem(kBowRootSlot, gemId); });
                hold(weaponId, 0);
                // 무기를 먼저 든다. 활을 든 채 볼트를 끼우면 쇠뇌로 바꿀 때 탄약 칸이 빈다.
                custom([=](RE::PlayerCharacter* p) {
                    auto* ammo = RE::TESForm::LookupByID<RE::TESAmmo>(ammoId);
                    auto* equip = RE::ActorEquipManager::GetSingleton();
                    if (!ammo || !equip) return;
                    p->AddObjectToContainer(ammo, nullptr, 20, nullptr);
                    equip->EquipObject(p, ammo, nullptr, 20, nullptr, false, true, false, true);
                    Bow::Begin(p);
                });
                wait(4.5f);  // 석궁의 장전 동작은 약 3초이고, 그동안 누른 공격은 버려진다.
                title(name);
                custom([=](RE::PlayerCharacter* p) {
                    AimPlayerAtPoint(p, ShowcaseSpot(p, kShowcaseAhead));
                    g_showcase.rainBefore = BowGemRuntime::Counts();
                    g_showcase.shotCursor = Bow::Cursor();
                    LogInfo(std::format("showcase: {} 쏘기 전 {}.", name, DescribeShowcaseRain(ammoId != kBowAmmo)));
                });
                list.push_back({ .kind = K::Hold, .value = draw, .right = true });
                wait(6.0f);
                custom([=](RE::PlayerCharacter* p) {
                    const auto shots = Bow::EventsSince(g_showcase.shotCursor);
                    Bow::End(p);
                    if (!rain) {
                        const auto bound = std::ranges::count_if(shots, [](const auto& e) { return e.kind == Bow::Kind::Launch && e.bound; });
                        LogInfo(std::format("showcase: {} 능력치가 붙은 발사 {}번.", name, bound));
                        if (bound == 0) ShowcaseFailed(std::format("{}에 능력치가 붙지 않음", name));
                        return;
                    }
                    const auto counts = BowGemRuntime::Counts();
                    const auto fell = counts.rainArrows - g_showcase.rainBefore.rainArrows;
                    const auto drawn = counts.rainArrowsDrawn - g_showcase.rainBefore.rainArrowsDrawn;
                    LogInfo(std::format("showcase: {} 떨어진 {}발, 그린 {}발.", name, fell, drawn));
                    if (fell == 0 || drawn != fell) {
                        auto* ammo = p->GetCurrentAmmo();
                        ShowcaseFailed(std::format("{} 떨어진 {}발, 그린 {}발, 탄약 {:08X}(기대 {:08X}) {}개 남음", name, fell, drawn,
                            ammo ? ammo->GetFormID() : 0, ammoId, ammo ? p->GetItemCount(ammo) : 0));
                    }
                });
            };
            shoot("화살비 (실제 발사)", "gem.RainOfArrows", kBowWeapon, kBowAmmo, 2.2f);
            if (auto* data = RE::TESDataHandler::GetSingleton()) {
                const auto* crossbow = data->LookupForm<RE::TESObjectWEAP>(0x801, "Dawnguard.esm");
                const auto* bolt = data->LookupForm<RE::TESAmmo>(0xBB3, "Dawnguard.esm");
                if (crossbow && bolt) {
                    shoot("우박 폭풍 (실제 발사)", "gem.HailstormRounds", crossbow->GetFormID(), bolt->GetFormID(), kCrossbowTriggerSec);
                    // 이 레벨의 미감정 석궁은 검은불 석궁이라, 스킬 없이 쏜 볼트에도 장비 능력치가 붙어야 한다.
                    shoot("볼트 한 발 (스킬 없이)", "gem.LightningArrow", crossbow->GetFormID(), bolt->GetFormID(), kCrossbowTriggerSec, false);
                }
            }

            hold(kIronSwordId, 0);
            view(true);
            scene("1인칭: 화염구 폭발, 반경 170", 3.6f, fireBurst);
            scene("1인칭: 천둥의 전령 번개", 2.2f, thunder);
            scene("1인칭: 독 폭발", 2.2f, poison);
            scene("1인칭: 얼음 폭발, 반경 320", 4.0f, [](RE::PlayerCharacter* p) {
                SkillExecution::SpawnAreaVfx(p->GetPosition(), FormIds::kVfxIceNova, 320.0f);
                ProjectileRuntime::DrawLinger(Core::LingerKind::Ice, p->GetPosition(), 320.0f);
                CameraShake::Play(Core::ShakeKind::IceNova, p->GetPosition());
            });
            scene("1인칭: 정신력 젬을 켤 때", 1.5f, [](RE::PlayerCharacter* p) {
                ModelEffects::PlayOnPlayer(ModelEffects::kAuraOn[0], 0.0f, p->GetScale(), Core::kAuraOnSec);
            });
            cyclone("1인칭: 회오리바람");
            for (const auto& [name, element] : { std::pair{ "1인칭: 회오리바람, 화염 궤적", Core::DamageType::Fire },
                     std::pair{ "1인칭: 회오리바람, 냉기 궤적", Core::DamageType::Cold }, std::pair{ "1인칭: 회오리바람, 번개 궤적", Core::DamageType::Lightning } }) {
                custom([element](RE::PlayerCharacter*) { CycloneRuntime::SetAutoTestElement(element); });
                cyclone(name);
            }
            custom([](RE::PlayerCharacter*) { CycloneRuntime::SetAutoTestElement(std::nullopt); });
            view(false);

            hour(23.0f);
            scene("밤: 화염구 폭발, 반경 170", 4.2f, fireBurst);
            scene("밤: 재의 전령 폭발", 3.2f, ashBurst);
            scene("밤: 천둥의 전령 번개", 2.2f, thunder);
            scene("밤: 독 폭발", 2.2f, poison);
            scene("밤: 주입 잔류물 셋", 2.6f, none, remnants);
            view(true);
            scene("밤 1인칭: 화염구 폭발", 3.6f, fireBurst);
            scene("밤 1인칭: 천둥의 전령 번개", 2.4f, thunder);
            view(false);
            return list;
        }

        // 캐릭터 생성 창과, 다른 모드가 새 게임 직후 띄워 게임을 멈추는 창(직업 선택 등)을 닫는다.
        void CloseShowcaseMenus(RE::UI* ui)
        {
            const auto now = Clock::now();
            if (g_showcase.panelScriptAt && now >= *g_showcase.panelScriptAt) {
                g_showcase.panelScriptAt.reset();
                UiHost::Call(UiHost::View::Panel, "eval", g_showcase.panelScript.c_str());
            }
            if (g_showcase.panelUntil && now >= *g_showcase.panelUntil) {
                g_showcase.panelUntil.reset();
                UiBridge::ClosePanelOnMainThread();
            }
            std::string_view name;
            if (ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME)) name = RE::RaceSexMenu::MENU_NAME;
            else if (ui && ui->GameIsPaused() && ui->IsMenuOpen("CustomMenu")) name = "CustomMenu";
            if (name.empty()) {
                g_showcase.nextMenuClose = now + std::chrono::seconds(3);
                return;
            }
            if (now < g_showcase.nextMenuClose) return;
            g_showcase.nextMenuClose = now + std::chrono::seconds(5);
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) {
                queue->AddMessage(name, RE::UI_MESSAGE_TYPE::kHide, nullptr);
                LogInfo(std::format("showcase: {} 닫기 요청.", name));
            }
        }

        // 창이 뜨면 회전이 끝나고, 계속 눌러도 엔진은 새 공격으로 치지 않는다. 회전하려고 누르던 중이었으면 뗐다가 처음부터 다시 누른다.
        void PressShowcaseSpinAgain(RE::PlayerCharacter* player)
        {
            using K = MeleeProbeAction::Kind;
            const auto index = g_melee.actionIndex;
            if (!g_melee.actionStarted || index >= g_melee.actions.size() || g_melee.actions[index].kind != K::Hold) return;
            const auto* held = player->GetEquippedObject(false);
            const auto* weapon = held ? held->As<RE::TESObjectWEAP>() : nullptr;
            if (!weapon || weapon->IsBow() || weapon->IsCrossbow()) return;
            const auto hold = g_melee.actions[index];
            g_melee.sentButtons += MeleeProbe::SendAttackButton(hold.right, 0.0f, hold.value);
            const std::array again{ MeleeProbeAction{ .kind = K::Wait, .value = 1.0f }, hold };
            g_melee.actions.insert(g_melee.actions.begin() + static_cast<std::ptrdiff_t>(index) + 1, again.begin(), again.end());
            ++g_melee.actionIndex;
            g_melee.actionStarted = false;
            g_showcase.head = {};
            LogInfo("showcase: 게임이 멈춰 누르던 버튼을 다시 누름.");
        }

        void TickShowcase(RE::PlayerCharacter* player)
        {
            // 화이트런 서쪽 감시탑의 뜰. 없거나 갈 수 없으면 화이트런 앞.
            constexpr std::array<RE::FormID, 2> kMarkers{ 0x000D8C46, kHOutdoorStartMarker };
            auto& show = g_showcase;
            const auto now = Clock::now();
            if (show.lastTick == Clock::time_point{}) show.lastTick = now;
            const auto frame = now - std::exchange(show.lastTick, now);
            const auto menuStops = CycloneRuntime::GetTelemetry().menuStops;
            const bool spinCut = std::exchange(show.menuStops, menuStops) != menuStops;
            if (spinCut || frame > std::chrono::milliseconds(500)) {
                // 다른 모드의 확인 창이 게임을 멈춘 동안에는 이 함수가 불리지 않는다. 연출도 멈춰 있었으므로 장면 시계도 그만큼 미룬다.
                // 금방 닫힌 창도 회전은 끝내므로 창이 끝낸 회전의 수도 본다.
                show.since += frame;
                show.sceneStart += frame;
                show.coc.at += frame;
                g_melee.actionStart += frame;
                PressShowcaseSpinAgain(player);
                return;
            }
            ProtectShowcase(player);
            SampleShowcaseHead(player, now);
            SampleShowcaseCamera(player);
            const auto elapsed = std::chrono::duration<double>(now - show.since).count();
            const auto next = [&](ShowcaseState::Step step) {
                show.step = step;
                show.since = now;
            };
            switch (show.step) {
            case ShowcaseState::Step::Travel:
                for (const auto id : kMarkers) {
                    if (id == show.marker || !MoveToHOrigin(player, id)) continue;
                    show.marker = id;
                    LogInfo(std::format("showcase: {:08X}로 이동.", id));
                    next(ShowcaseState::Step::Arrive);
                    return;
                }
                FinishAndScheduleQuit("showcase: 야외 장소로 가지 못했습니다.");
                return;
            case ShowcaseState::Step::Arrive: {
                if (!AtHOrigin(player, show.marker, true)) {
                    if (elapsed > 60.0) next(ShowcaseState::Step::Travel);
                    return;
                }
                if (elapsed < 6.0) return;
                if (auto ground = OpenShowcaseGround(player)) {
                    ground->z += 10.0f;
                    player->SetPosition(*ground, true);
                }
                if (auto* sky = RE::Sky::GetSingleton()) {
                    constexpr RE::FormID kSkyrimClear = 0x0000081A;
                    if (auto* clear = RE::TESForm::LookupByID<RE::TESWeather>(kSkyrimClear)) sky->ForceWeather(clear, true);
                }
                next(ShowcaseState::Step::Settle);
                return;
            }
            case ShowcaseState::Step::Settle: {
                if (elapsed < 4.0) return;
                show.home = player->GetPosition();
                show.yaw = FlattestShowcaseYaw(player);
                player->SetAngle({ 0.0f, 0.0f, show.yaw });
                if (auto* map = RE::ControlMap::GetSingleton()) map->ToggleControls(static_cast<RE::ControlMap::UEFlag>(kNamesPlayerControls), true, false);
                if (auto* calendar = RE::Calendar::GetSingleton(); calendar && calendar->gameHour) calendar->gameHour->value = 13.0f;
                // 치명타 시 시전 측정은 실제로 갖출 수 있는 빌드여야 하므로 요구 능력치를 그대로 본다.
                if (g_config && !g_cfg.dev10 && !g_hasSavedEnforceGemReq && g_cfg.showcaseScenes != AutoTestMarker::ShowcaseScenes::Coc) {
                    g_savedEnforceGemReq = std::exchange(g_config->enforceGemRequirements, false);
                    g_hasSavedEnforceGemReq = true;
                }
                // 연출을 가리지 않게 연출 자리 뒤에 세운다. 연출 자리를 겨눈 투사체는 앞의 표적에 맞는다.
                // 개발판 시험은 화살 하나가 둘을 꿰뚫도록 한 줄로 세운다.
                // 장비 장면은 은신과 조준을 보고 젬 장면은 적을 벌려 세우므로, 필요한 적만 그때그때 세운다.
                const auto spots = g_cfg.dev10 ? std::vector{ std::pair{ 300.0f, 0.0f }, std::pair{ 420.0f, 0.0f } } :
                    g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Gear || g_cfg.UsesGemScenes() ||
                        g_cfg.showcaseScenes == AutoTestMarker::ShowcaseScenes::Coc ? std::vector<std::pair<float, float>>{} :
                    std::vector{ std::pair{ kShowcaseAhead + 140.0f, kShowcaseRight }, std::pair{ kShowcaseAhead + 240.0f, kShowcaseRight + 200.0f } };
                for (const auto& [forward, side] : spots) {
                    const auto handle = SpawnNpcInFrontOfPlayer(player, kGemsTargetNpcId, forward, side, 5000.0f, false);
                    if (const auto actor = handle.get()) {
                        actor->EnableAI(false);
                        g_melee.targets.push_back(handle);
                    }
                }
                g_melee.actions = g_cfg.dev10 ? BuildDev10Actions() : BuildShowcaseActions();
                g_melee.actionIndex = 0;
                g_melee.actionStarted = false;
                next(ShowcaseState::Step::Play);
                return;
            }
            case ShowcaseState::Step::Play:
                if (elapsed < 2.0) return;
                while (g_melee.actionIndex < g_melee.actions.size() && PumpMeleeProbeAction(player, now)) {
                    ++g_melee.actionIndex;
                    g_melee.actionStarted = false;
                }
                if (g_melee.actionIndex < g_melee.actions.size() || g_cfg.dev10) return;
                g_session.completedNormally = true;
                FinishAndScheduleQuit("연출 장면을 모두 실행했습니다.");
                return;
            }
        }
