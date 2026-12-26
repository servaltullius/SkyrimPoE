#pragma once

namespace SkyrimPoE::Core
{
    class StatEngine;
}

// 까마귀 외투의 일시적 소환수 제한(결정 549). 엔진이 소환수 제한을 묻는 자리에서 값을 더한다.
namespace SkyrimPoE::Runtime::SummonLimitRuntime
{
    void Install(Core::StatEngine* engine);
}
