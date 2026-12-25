#pragma once

#include "core/CameraShake.h"
#include "core/Types.h"

// 큰 타격이 난 자리에서 화면을 짧게 흔든다. INI의 [Camera] ShakeScale로 줄이거나 끈다. 주 갱신에서만 부른다.
namespace SkyrimPoE::Runtime::CameraShake
{
    void Initialize(const Core::Config* config);
    void Play(Core::ShakeKind kind, const RE::NiPoint3& at);
}
