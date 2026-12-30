#include "PCH.h"
#include "runtime/GearPictures.h"

#include "core/PictureCutout.h"
#include "runtime/UiHost.h"

#include <nlohmann/json.hpp>

#include <map>

namespace SkyrimPoE::Runtime::GearPictures
{
    namespace
    {
        using Clock = std::chrono::steady_clock;
        using json = nlohmann::json;
        namespace W32 = REX::W32;
        template <class T>
        using ComPtr = W32::ComPtr<T>;

        constexpr std::uint32_t kShotSide = 640;   // 찍는 크기. 큰 그림의 두 배라 가장자리가 매끈하다.
        constexpr std::uint32_t kBigSide = 320;    // 고른 장비와 인형의 큰 칸
        constexpr std::uint32_t kSmallSide = 128;  // 가방 줄과 작은 칸
        constexpr float kFitMargin = 1.08F;        // 원근 때문에 경계 구가 조금 더 크게 보인다
        constexpr int kSettleFrames = 3;           // 모형이 붙은 뒤 셰이더 값이 자리 잡는 시간
        constexpr auto kGlowTime = 300ms;          // 마법부여 빛이 켜지는 시간
        constexpr auto kTextureWait = 1500ms;
        constexpr auto kLoadLimit = 5s;
        constexpr int kMaxTries = 2;
        constexpr int kReadbackFrames = 2;         // 이보다 일찍 읽으면 GPU를 기다리게 된다
        constexpr std::size_t kMaxKept = 96;
        constexpr auto kUnusedFor = 3s;            // 페이지가 옛 그림을 놓을 때까지
        constexpr auto kMenuRetry = 500ms;
        constexpr auto kUpdateGap = 100ms;

        enum class Stage : std::uint8_t
        {
            Waiting,
            Ready,
            Failed,
        };

        struct PageTexture
        {
            ComPtr<W32::ID3D11ShaderResourceView> view;
            UiHost::PageImage image;
        };

        struct Entry
        {
            Stage stage{ Stage::Waiting };
            int tries{ 0 };
            Clock::time_point lastWanted{};
            PageTexture big;
            PageTexture tile; // small은 Windows 헤더가 char로 바꾼다
        };

        // 지금 3D 관리자가 불러온 장비
        struct Job
        {
            RE::FormID form{ 0 };
            Clock::time_point loadedAt{};
            Clock::time_point attachedAt{};
            int attachedFrames{ 0 };
            bool glows{ false };
        };

        // 찍은 두 장을 CPU로 읽어 오는 중
        struct Readback
        {
            RE::FormID form{ 0 };
            int frames{ 0 };
            ComPtr<W32::ID3D11Texture2D> black;
            ComPtr<W32::ID3D11Texture2D> white;
        };

        // 화면과 같은 크기의 전용 그림판. 장비를 그릴 때만 게임의 첫 렌더 대상 자리에 끼운다.
        struct Canvas
        {
            std::uint32_t width{ 0 };
            std::uint32_t height{ 0 };
            ComPtr<W32::ID3D11Texture2D> texture;
            ComPtr<W32::ID3D11RenderTargetView> target;
        };

        bool g_installed = false;
        bool g_broken = false;  // 그림판이나 텍스처를 만들 수 없다. 이 세션 동안 종류별 그림만 쓴다.
        bool g_changed = false;
        Clock::time_point g_lastUpdate{};
        Clock::time_point g_lastMenuRequest{};
        std::map<RE::FormID, Entry> g_entries;
        std::vector<RE::FormID> g_owned;
        std::vector<RE::FormID> g_shown;
        std::vector<RE::FormID> g_wanted;  // 두 목록에서 고른, 그림을 만들어 둘 장비
        bool g_studioOpen = false;
        bool g_userInputWas = true;
        Job g_job;
        Readback g_readback;
        Canvas g_canvas;

        void Break(std::string_view reason)
        {
            if (!g_broken) {
                g_broken = true;
                g_changed = true;
                SKSE::log::warn("GearPictures: item models cannot be drawn, using the bundled pictures: {}.", reason);
            }
        }

        [[nodiscard]] bool Succeeded(W32::HRESULT result) noexcept { return result >= 0; }

        W32::D3D11_TEXTURE2D_DESC Describe(std::uint32_t width, std::uint32_t height)
        {
            W32::D3D11_TEXTURE2D_DESC desc{};
            desc.width = width;
            desc.height = height;
            desc.mipLevels = 1;
            desc.arraySize = 1;
            desc.format = W32::DXGI_FORMAT_R8G8B8A8_UNORM;
            desc.sampleDesc.count = 1;
            desc.usage = W32::D3D11_USAGE_DEFAULT;
            return desc;
        }

        // 렌더 대상과 깊이 버퍼의 크기가 다르면 D3D11이 묶지 않으므로 지금 대상과 같은 크기로 만든다.
        bool PrepareCanvas(W32::ID3D11Device& device, W32::ID3D11RenderTargetView& current)
        {
            ComPtr<W32::ID3D11Resource> resource;
            current.GetResource(resource.GetAddressOf());
            ComPtr<W32::ID3D11Texture2D> texture;
            if (!resource.Get() || !Succeeded(resource->QueryInterface(
                    W32::IID_ID3D11Texture2D, reinterpret_cast<void**>(texture.GetAddressOf())))) {
                return false;
            }
            W32::D3D11_TEXTURE2D_DESC screen{};
            texture->GetDesc(&screen);
            if (g_canvas.target.Get() && g_canvas.width == screen.width && g_canvas.height == screen.height) {
                return true;
            }
            g_canvas = {};
            auto desc = Describe(screen.width, screen.height);
            desc.bindFlags = W32::D3D11_BIND_RENDER_TARGET;
            if (!Succeeded(device.CreateTexture2D(&desc, nullptr, g_canvas.texture.GetAddressOf())) ||
                !Succeeded(device.CreateRenderTargetView(g_canvas.texture.Get(), nullptr, g_canvas.target.GetAddressOf()))) {
                g_canvas = {};
                return false;
            }
            g_canvas.width = screen.width;
            g_canvas.height = screen.height;
            SKSE::log::info("GearPictures: drawing item models on a {}x{} canvas.", screen.width, screen.height);
            return true;
        }

        // 엔진은 렌더 대상 번호로 RTV를 찾아 묶는다(AE ID 77247). 그 자리를 전용 그림판으로 바꿔 두면
        // 인벤토리 3D가 화면 대신 그림판에 그려진다. 그리는 범위는 앞서 그린 UI의 것이 남아 있으므로 함께 바꾼다.
        // 해상도를 낮춰 그리는 업스케일러를 쓰면 UI의 범위가 그림판보다 커서 모형이 밖으로 나간다.
        class CanvasScope
        {
        public:
            explicit CanvasScope(W32::ID3D11RenderTargetView*& slot) :
                _state(RE::BSGraphics::RendererShadowState::GetSingleton()->GetRuntimeData()), _slot(slot), _screen(slot), _viewPort(_state.viewPort)
            {
                Bind(g_canvas.target.Get(), { 0.0F, 0.0F, static_cast<float>(g_canvas.width), static_cast<float>(g_canvas.height), 0.0F, 1.0F });
            }
            ~CanvasScope() { Bind(_screen, _viewPort); }
            CanvasScope(const CanvasScope&) = delete;
            CanvasScope& operator=(const CanvasScope&) = delete;

        private:
            void Bind(W32::ID3D11RenderTargetView* target, const W32::D3D11_VIEWPORT& viewPort)
            {
                _slot = target;
                _state.viewPort = viewPort;
                _state.stateUpdateFlags.set(RE::BSGraphics::ShaderFlags::DIRTY_RENDERTARGET, RE::BSGraphics::ShaderFlags::DIRTY_VIEWPORT);
            }

            RE::BSGraphics::RendererShadowState::FLAT_RUNTIME_DATA& _state;
            W32::ID3D11RenderTargetView*& _slot;
            W32::ID3D11RenderTargetView* _screen;
            W32::D3D11_VIEWPORT _viewPort;
        };

        // TAA가 켜져 있으면 장비 장면도 카메라를 흔들고 앞 프레임과 섞어(AE ID 52727) 한 번만 찍은 그림이 흐려진다.
        class SteadyCameraScope
        {
        public:
            SteadyCameraScope()
            {
                auto* manager = RE::ImageSpaceManager::GetSingleton();
                _taa = manager ? manager->GetRuntimeData().BSImagespaceShaderISTemporalAA : nullptr;
                if (_taa) {
                    _wasOn = std::exchange(_taa->taaEnabled, false);
                }
            }
            ~SteadyCameraScope()
            {
                if (_taa) {
                    _taa->taaEnabled = _wasOn;
                }
            }
            SteadyCameraScope(const SteadyCameraScope&) = delete;
            SteadyCameraScope& operator=(const SteadyCameraScope&) = delete;

        private:
            RE::ImageSpaceManager::UNK_BSImagespaceShaderISTemporalAA* _taa{ nullptr };
            bool _wasOn{ false };
        };

        void CloseStudio()
        {
            if (!g_studioOpen) {
                return;
            }
            g_studioOpen = false;
            g_job = {};
            // 그사이 인벤토리 같은 메뉴가 열렸으면 3D 관리자는 그 메뉴의 것이다.
            auto* ui = RE::UI::GetSingleton();
            auto* manager = RE::Inventory3DManager::GetSingleton();
            if (ui && manager && !ui->IsItemMenuOpen()) {
                manager->UnloadInventoryItem();
                manager->End3D();
                manager->GetRuntimeData().enableUserInput = g_userInputWas;
            }
        }

        void Fail(RE::FormID form, std::string_view reason)
        {
            auto& entry = g_entries[form];
            ++entry.tries;
            entry.stage = Stage::Failed;
            g_changed = true;
            SKSE::log::warn("GearPictures: item {:08X} was not drawn: {}.", form, reason);
        }

        RE::FormID NextForm()
        {
            const auto next = std::ranges::find_if(g_wanted, [](RE::FormID form) {
                return form != g_readback.form && g_entries[form].stage == Stage::Waiting;
            });
            return next != g_wanted.end() ? *next : 0;
        }

        bool HasWork()
        {
            return g_readback.form != 0 || NextForm() != 0;
        }

        void StartJob(RE::Inventory3DManager& manager, RE::FormID form)
        {
            manager.UnloadInventoryItem();
            auto* object = RE::TESForm::LookupByID<RE::TESBoundObject>(form);
            if (!object) {
                g_job = {};
                Fail(form, "it is not an item");
                return;
            }
            const auto* enchantable = object->As<RE::TESEnchantableForm>();
            g_job = { .form = form, .loadedAt = Clock::now(), .glows = enchantable && enchantable->formEnchanting };
            manager.LoadInventoryItem(object, nullptr);
        }

        RE::NiAVObject* AttachedModel(const RE::Inventory3DManager& manager)
        {
            // 1인칭 모형이 같은 무기는 앞서 올린 모형을 다시 쓰고, 그 itemBase는 첫 무기로 남는다(AE ID 51758).
            // 그래서 itemBase를 보지 않는다. StartJob이 앞 모형을 숨기므로 마지막 모형이 보이면 이번 장비의 것이다.
            const auto& runtime = manager.GetRuntimeData();
            if (runtime.loadTask || runtime.loadedModels.empty()) {
                return nullptr;
            }
            auto* model = runtime.loadedModels.back().spModel.get();
            return model && !model->GetAppCulled() && model->worldBound.radius > 0.0F ? model : nullptr;
        }

        bool TexturesLoaded(RE::NiAVObject& model)
        {
            bool loaded = true;
            const auto check = [&](const RE::NiSourceTexture* texture) {
                const auto* data = texture ? texture->rendererTexture : nullptr;
                loaded = loaded && (!texture || (data && data->resourceView));
            };
            RE::BSVisit::TraverseScenegraphGeometries(&model, [&](RE::BSGeometry* geometry) {
                auto* property = geometry->GetGeometryRuntimeData().shaderProperty.get();
                auto* material = property ? property->GetBaseMaterial() : nullptr;
                if (material && material->GetType() == RE::BSShaderMaterial::Type::kLighting) {
                    const auto* lighting = static_cast<const RE::BSLightingShaderMaterialBase*>(material);
                    check(lighting->diffuseTexture.get());
                    check(lighting->normalTexture.get());
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            return loaded;
        }

        // 모형을 시야 한가운데로 옮기고 경계 구가 찍는 네모를 채우게 키우거나 줄인다. 카메라는 원점에서 -Y를 보고 오른쪽이 -X다.
        bool FitModel(RE::NiAVObject& model, const RE::NiFrustum& view, std::uint32_t side)
        {
            const auto bound = model.worldBound;
            const float depth = -bound.center.y;
            const float unitsPerPixel = std::min(std::abs(view.fRight - view.fLeft) * depth / static_cast<float>(g_canvas.width),
                std::abs(view.fTop - view.fBottom) * depth / static_cast<float>(g_canvas.height));
            const float radius = static_cast<float>(side) * 0.5F * unitsPerPixel / kFitMargin;
            if (!std::isfinite(radius) || radius <= 0.0F || bound.radius <= 0.0F) {
                return false;
            }
            const float scale = radius / bound.radius;
            const RE::NiPoint3 middle{ -(view.fLeft + view.fRight) * 0.5F * depth, -depth, (view.fTop + view.fBottom) * 0.5F * depth };
            model.local.translate = middle + (model.local.translate - bound.center) * scale;
            model.local.scale *= scale;
            RE::NiUpdateData update{ 0.0F, RE::NiUpdateData::Flag::kDirty };
            model.Update(update);
            return true;
        }

        bool PrepareReadback(W32::ID3D11Device& device, std::uint32_t side)
        {
            if (g_readback.black.Get()) {
                W32::D3D11_TEXTURE2D_DESC current{};
                g_readback.black->GetDesc(&current);
                if (current.width == side) {
                    return true;
                }
            }
            g_readback = {};
            auto desc = Describe(side, side);
            desc.usage = W32::D3D11_USAGE_STAGING;
            desc.cpuAccessFlags = W32::D3D11_CPU_ACCESS_READ;
            return Succeeded(device.CreateTexture2D(&desc, nullptr, g_readback.black.GetAddressOf())) &&
                Succeeded(device.CreateTexture2D(&desc, nullptr, g_readback.white.GetAddressOf()));
        }

        bool MakePageTexture(W32::ID3D11Device& device, const Core::Picture& picture, const std::string& name, PageTexture& out)
        {
            auto desc = Describe(picture.width, picture.height);
            desc.usage = W32::D3D11_USAGE_IMMUTABLE;
            desc.bindFlags = W32::D3D11_BIND_SHADER_RESOURCE;
            const W32::D3D11_SUBRESOURCE_DATA data{ picture.rgba.data(), picture.width * 4, 0 };
            ComPtr<W32::ID3D11Texture2D> texture;
            if (!Succeeded(device.CreateTexture2D(&desc, &data, texture.GetAddressOf())) ||
                !Succeeded(device.CreateShaderResourceView(texture.Get(), nullptr, out.view.GetAddressOf()))) {
                return false;
            }
            out.image = UiHost::AddPageImage(name, out.view.Get(), picture.width, picture.height);
            return out.image.id != 0;
        }

        void Drop(Entry& entry)
        {
            UiHost::RemovePageImage(entry.big.image.id);
            UiHost::RemovePageImage(entry.tile.image.id);
            entry.big = {};
            entry.tile = {};
        }

        void FinishReadback(W32::ID3D11Device& device, W32::ID3D11DeviceContext& context)
        {
            if (g_readback.form == 0 || ++g_readback.frames <= kReadbackFrames) {
                return;
            }
            W32::D3D11_MAPPED_SUBRESOURCE black{};
            W32::D3D11_MAPPED_SUBRESOURCE white{};
            constexpr auto kNoWait = static_cast<std::uint32_t>(W32::D3D11_MAP_FLAG_DO_NOT_WAIT);
            // 흰 바탕을 나중에 복사했으므로 그것이 끝났으면 둘 다 끝났다.
            if (!Succeeded(context.Map(g_readback.white.Get(), 0, W32::D3D11_MAP_READ, kNoWait, &white))) {
                if (g_readback.frames > 600) {
                    Fail(std::exchange(g_readback.form, 0), "the picture could not be read back");
                }
                return;
            }
            std::optional<Core::Picture> picture;
            if (Succeeded(context.Map(g_readback.black.Get(), 0, W32::D3D11_MAP_READ, 0, &black))) {
                W32::D3D11_TEXTURE2D_DESC desc{};
                g_readback.white->GetDesc(&desc);
                const auto bytes = [&](const W32::D3D11_MAPPED_SUBRESOURCE& mapped) {
                    return std::span(static_cast<const std::uint8_t*>(mapped.data), static_cast<std::size_t>(mapped.rowPitch) * desc.height);
                };
                if (black.rowPitch == white.rowPitch) {
                    picture = Core::CutOutPicture(bytes(black), bytes(white), desc.width, desc.height, white.rowPitch);
                }
                context.Unmap(g_readback.black.Get(), 0);
            }
            context.Unmap(g_readback.white.Get(), 0);

            const auto form = std::exchange(g_readback.form, 0);
            if (!picture) {
                Fail(form, "nothing was visible");
                return;
            }
            Core::LightenPicture(*picture);
            const auto* object = RE::TESForm::LookupByID(form);
            if (object && object->Is(RE::FormType::Weapon)) {
                *picture = Core::LayDiagonally(std::move(*picture));
                Core::LiftThinPicture(*picture);
            }
            auto& entry = g_entries[form];
            const auto big = Core::ShrinkPicture(*picture, kBigSide);
            if (!MakePageTexture(device, big, std::format("gear-{:08X}-big", form), entry.big) ||
                !MakePageTexture(device, Core::ShrinkPicture(big, kSmallSide), std::format("gear-{:08X}-small", form), entry.tile)) {
                Drop(entry);
                Fail(form, "its page image could not be made");
                return;
            }
            entry.stage = Stage::Ready;
            g_changed = true;
        }

        // 한 프레임에 한 걸음: 불러오기 → 모형이 붙고 텍스처가 갖춰지기를 기다리기 → 검은·흰 바탕에 그려 복사하기.
        void Step()
        {
            auto* ui = RE::UI::GetSingleton();
            auto* manager = RE::Inventory3DManager::GetSingleton();
            auto* scene = RE::UI3DSceneManager::GetSingleton();
            auto* renderer = RE::BSGraphics::Renderer::GetSingleton();
            if (!ui || !manager || !scene || !renderer || g_broken) {
                return;
            }
            auto& data = renderer->GetRuntimeData();
            auto* device = data.forwarder;
            auto* context = data.context;
            if (!device || !context) {
                return;
            }
            FinishReadback(*device, *context);
            if (ui->IsItemMenuOpen()) {
                return;
            }

            if (g_job.form == 0 || g_entries[g_job.form].stage != Stage::Waiting) {
                g_job = {};
                const auto form = NextForm();
                if (form == 0) {
                    return;
                }
                if (!g_studioOpen) {
                    manager->Begin3D(RE::INTERFACE_LIGHT_SCHEME::kInventory);
                    // 패널에서 움직인 마우스가 모형을 돌리지 않게 막고, 끝나면 되돌린다.
                    g_userInputWas = std::exchange(manager->GetRuntimeData().enableUserInput, false);
                    g_studioOpen = true;
                }
                StartJob(*manager, form);
                return;
            }

            const auto targetIndex = static_cast<std::int32_t>(RE::BSGraphics::RendererShadowState::GetSingleton()->GetRuntimeData().renderTargets[0]);
            if (targetIndex < 0 || targetIndex >= static_cast<std::int32_t>(RE::RENDER_TARGETS::kTOTAL) || !data.renderTargets[targetIndex].RTV) {
                if (Clock::now() - g_job.loadedAt > kLoadLimit) {
                    Break("the game has no render target to draw on");
                }
                return;
            }
            auto*& slot = data.renderTargets[targetIndex].RTV;
            if (!PrepareCanvas(*device, *slot)) {
                Break("the canvas could not be created");
                return;
            }

            const CanvasScope canvas{ slot };
            auto* model = AttachedModel(*manager);
            const auto now = Clock::now();
            if (!model) {
                // 다 불러온 모형은 관리자가 그릴 때 붙는다.
                manager->Render();
                if (now - g_job.loadedAt > kLoadLimit) {
                    Fail(std::exchange(g_job.form, 0), "its model did not load");
                }
                return;
            }
            if (g_job.attachedFrames++ == 0) {
                g_job.attachedAt = now;
            }
            const auto attachedFor = now - g_job.attachedAt;
            const bool settled = g_job.attachedFrames > kSettleFrames && (!g_job.glows || attachedFor >= kGlowTime) &&
                (attachedFor >= kTextureWait || TexturesLoaded(*model));
            if (!settled || g_readback.form != 0) {
                manager->Render();
                return;
            }

            const auto side = std::min({ kShotSide, g_canvas.width, g_canvas.height });
            if (!PrepareReadback(*device, side)) {
                Break("the readback textures could not be created");
                return;
            }
            if (!FitModel(*model, scene->viewFrustum, side)) {
                Fail(std::exchange(g_job.form, 0), "its size is unknown");
                return;
            }
            const std::uint32_t left = (g_canvas.width - side) / 2;
            const std::uint32_t top = (g_canvas.height - side) / 2;
            const W32::D3D11_BOX box{ left, top, 0, left + side, top + side, 1 };
            {
                const SteadyCameraScope steady;
                for (const auto& [shade, copy] : { std::pair{ 0.0F, g_readback.black.Get() }, std::pair{ 1.0F, g_readback.white.Get() } }) {
                    const float background[4]{ shade, shade, shade, 1.0F };
                    context->ClearRenderTargetView(g_canvas.target.Get(), background);
                    manager->Render();
                    context->CopySubresourceRegion(copy, 0, 0, 0, 0, g_canvas.texture.Get(), 0, &box);
                }
            }
            g_readback.form = std::exchange(g_job.form, 0);
            g_readback.frames = 0;
        }

        // 영상(무비) 없는 메뉴. 엔진은 이 플래그의 메뉴가 떠 있을 때만 인벤토리 3D를 그리고(AE ID 82076),
        // 메뉴를 그리는 때에 PostDisplay를 부른다.
        class StudioMenu final : public RE::IMenu
        {
        public:
            StudioMenu()
            {
                depthPriority = 10;
                menuFlags.set(Flag::kDisablePauseMenu, Flag::kAllowSaving);
            }
            ~StudioMenu() override { CloseStudio(); }

            static RE::IMenu* Create() { return new StudioMenu(); }

            RE::UI_MESSAGE_RESULTS ProcessMessage(RE::UIMessage& message) override
            {
                switch (*message.type) {
                    case RE::UI_MESSAGE_TYPE::kShow:
                        return RE::UI_MESSAGE_RESULTS::kHandled;
                    case RE::UI_MESSAGE_TYPE::kHide:
                    case RE::UI_MESSAGE_TYPE::kForceHide:
                        CloseStudio();
                        return RE::UI_MESSAGE_RESULTS::kHandled;
                    default:
                        return RE::UI_MESSAGE_RESULTS::kPassOn;
                }
            }
            void AdvanceMovie(float, std::uint32_t) override {}
            void PostDisplay() override { Step(); }
            void RefreshPlatform() override {}
        };

        void ChooseWanted()
        {
            auto wanted = Core::ChoosePictures(g_shown, g_owned, kMaxKept);
            g_changed = g_changed || wanted != g_wanted;
            g_wanted = std::move(wanted);
        }

        void DropUnused(Clock::time_point now)
        {
            while (g_entries.size() > kMaxKept) {
                const auto oldest = std::ranges::min_element(g_entries, {}, [](const auto& pair) { return pair.second.lastWanted; });
                if (now - oldest->second.lastWanted < kUnusedFor || oldest->first == g_readback.form || oldest->first == g_job.form) {
                    return;
                }
                Drop(oldest->second);
                g_entries.erase(oldest);
            }
        }
    }

    void Install()
    {
        if (auto* ui = RE::UI::GetSingleton(); ui && !g_installed) {
            ui->Register(kMenuName, StudioMenu::Create);
            g_installed = true;
        }
    }

    void SetOwned(std::vector<RE::FormID> forms)
    {
        g_owned = std::move(forms);
        ChooseWanted();
    }

    void SetShown(std::vector<RE::FormID> forms)
    {
        g_shown = std::move(forms);
        ChooseWanted();
    }

    void Tick(bool visible)
    {
        auto* ui = RE::UI::GetSingleton();
        auto* queue = RE::UIMessageQueue::GetSingleton();
        if (!g_installed || !ui || !queue) {
            return;
        }
        const auto now = Clock::now();
        if (visible) {
            for (const auto form : g_wanted) {
                g_entries[form].lastWanted = now;
            }
            DropUnused(now);
        }
        const bool work = visible && !g_broken && UiHost::CanAddPageImages() && HasWork();
        // 메뉴 요청은 다음 메뉴 처리 때 실행된다. 그사이 같은 요청을 되풀이하지 않는다.
        if (work == ui->IsMenuOpen(kMenuName)) {
            g_lastMenuRequest = {};
        } else if (now - g_lastMenuRequest >= kMenuRetry) {
            g_lastMenuRequest = now;
            queue->AddMessage(kMenuName, work ? RE::UI_MESSAGE_TYPE::kShow : RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }
    }

    std::optional<std::string> TakeUpdate()
    {
        const auto now = Clock::now();
        if (!g_changed || now - g_lastUpdate < kUpdateGap) {
            return std::nullopt;
        }
        g_changed = false;
        g_lastUpdate = now;
        json ready = json::object();
        json failed = json::array();
        for (const auto form : g_wanted) {
            const auto& entry = g_entries[form];
            if (entry.stage == Stage::Ready) {
                ready[std::to_string(form)] = { { "big", entry.big.image.url }, { "small", entry.tile.image.url } };
            } else if (entry.stage == Stage::Failed) {
                failed.push_back(form);
            }
        }
        const bool live = g_installed && !g_broken && UiHost::CanAddPageImages();
        return json{ { "live", live }, { "ready", std::move(ready) }, { "failed", std::move(failed) } }.dump();
    }

    void ResendAll()
    {
        g_changed = true;
        // 불러오지 못한 장비는 패널을 다시 열 때 한 번 더 해 본다.
        for (auto& [form, entry] : g_entries) {
            if (entry.stage == Stage::Failed && entry.tries < kMaxTries) {
                entry.stage = Stage::Waiting;
            }
        }
    }
}
