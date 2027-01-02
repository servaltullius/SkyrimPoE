#pragma once

#include "core/ElementalInfusions.h"
#include "core/SoundCues.h"

#include <algorithm>

// 스킬 소리를 게임 세계의 한 지점에서 낸다. 요청은 어느 스레드에서나 할 수 있고, 엔진 호출은 주 갱신의 Update에서만 한다.
// 소리 폼이 없는 판(0.5 ESP)에서는 독 폭발만 기본 게임의 독 침 소리로 대신하고 나머지는 내지 않는다.
namespace SkyrimPoE::Runtime::SoundEffects
{
    using Core::SoundCue;

    void Play(SoundCue cue, const RE::NiPoint3& at, double delaySec = 0.0);
    // 이 소리의 폼이 지금 ESP에 있는지. 1.0 개발판이 아니면 없다.
    [[nodiscard]] bool Has(SoundCue cue);
    // 반복음. 갱신마다 부르는 동안만 이어지고, 같은 종류는 가장 가까운 하나만 들린다.
    // volume은 파일에 대한 배율이고, 이어지는 동안 바꿔 부르면 소리도 따라 바뀐다.
    void Hold(SoundCue cue, const RE::NiPoint3& at, float volume = 1.0f);
    void Update(double seconds, bool paused);
    void Reset();

    // 원소별 소리 셋(화염, 냉기, 번개) 가운데 하나. first는 화염 소리다. 원소가 아니면 번개 소리를 쓴다.
    [[nodiscard]] constexpr SoundCue ForInfusion(SoundCue first, Core::InfusionKind kind) noexcept
    {
        const auto offset = std::min<std::size_t>(Core::Index(kind), 2);
        return static_cast<SoundCue>(static_cast<std::size_t>(first) + offset);
    }
}
