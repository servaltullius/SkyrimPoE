#include "core/ContentFeatures.h"

#include <atomic>

namespace SkyrimPoE::Core
{
    namespace
    {
        std::atomic<std::uint32_t> g_packageGeneration{ 0 };
        thread_local const ContentFeatures* g_testFeatures = nullptr;
    }

    void SetActiveContentGeneration(std::uint32_t packageGeneration) noexcept
    {
        g_packageGeneration.store(packageGeneration, std::memory_order_release);
    }

    std::uint32_t ActiveContentGeneration() noexcept
    {
        return g_packageGeneration.load(std::memory_order_acquire);
    }

    ContentFeatures ActiveContentFeatures() noexcept
    {
        return g_testFeatures ? *g_testFeatures : ContentFeaturesFor(ActiveContentGeneration());
    }

    ScopedContentFeaturesForTest::ScopedContentFeaturesForTest(ContentFeatures features) noexcept
        : features_(features), previous_(g_testFeatures)
    {
        g_testFeatures = &features_;
    }

    ScopedContentFeaturesForTest::~ScopedContentFeaturesForTest()
    {
        g_testFeatures = previous_;
    }
}
