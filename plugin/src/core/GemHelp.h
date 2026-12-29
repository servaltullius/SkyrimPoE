#pragma once

#include "core/DataPack.h"

#include <cstdint>
#include <string>

namespace SkyrimPoE::Core
{
    // 젬 설명 틀의 {키}를 그 레벨의 실제 수치로 채운다.
    // {키}는 스탯 값, {키/1000}은 나눈 값, {-키}는 부호를 뒤집은 값, {@attack}은 공격 피해 배율(%), {@spirit}은 추가 정신력 예약이다.
    // 품질이 붙은 젬은 그 품질이 주는 효과를, 보조 젬은 비용 배수와 추가 정신력을 뒤에 붙인다. 설명이 없으면 빈 문자열.
    [[nodiscard]] std::string BuildGemHelpText(const SkillEffectDefinition& gem, std::uint8_t level, std::uint8_t quality = 0);

    // 보조 젬의 짧은 효과(예: 주문 피해 +25%, 치명타 없음). 같은 {키}를 쓰고, 없으면 빈 문자열.
    [[nodiscard]] std::string BuildGemEffectText(const SkillEffectDefinition& gem, std::uint8_t level);
}
