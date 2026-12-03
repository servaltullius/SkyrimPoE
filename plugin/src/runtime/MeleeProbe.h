#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace RE
{
    class Actor;
    class HitData;
    class PlayerCharacter;
}

namespace SkyrimPoE::Runtime
{
    // P4b-4 R0(계획 12.4): 원본 무기 공격(MCO 포함)의 시작·적중 신호를 게임에서 기록하는 탐침.
    // AutoTest `melee` 모드만 켜고 끈다. 꺼져 있으면 훅의 기록 호출은 원자 변수 하나만 읽고 돌아간다.
    // 기록하는 것:
    //  - 플레이어 그래프에 들어가는 이벤트(NotifyAnimationGraph 훅)와 원래 함수의 반환값
    //  - 플레이어 그래프가 내보내는 이벤트(BSAnimationGraphEvent 싱크)
    //  - SKSE ActionEvent(무기 휘두르기 등)
    //  - 플레이어가 공격자인 HitData(무기·attackData 이벤트 이름과 플래그·대상·피해·훅 자리)
    // 기록마다 엔진 프레임, 시작부터의 밀리초, 스레드 ID(주 스레드면 표시)를 붙인다.
    namespace MeleeProbe
    {
        struct Entry
        {
            std::uint64_t frame = 0;
            double ms = 0.0;
            std::uint32_t threadId = 0;
            bool mainThread = false;
            std::string kind;
            std::string text;
        };

        [[nodiscard]] bool Active() noexcept;

        // 주 스레드에서 부른다. 싱크를 붙이고 기록을 비운 뒤 켠다.
        void Begin(RE::PlayerCharacter* player);
        // 주 스레드에서 부른다. 끄고 싱크를 떼고 기록을 돌려준다.
        std::vector<Entry> End(RE::PlayerCharacter* player);

        // 단계 표시(어느 경우의 기록인지 가르는 줄).
        void Mark(std::string_view label);

        // 훅에서 부른다. 꺼져 있으면 바로 돌아간다.
        void RecordNotify(std::string_view eventName, bool result, bool fromPlugin);
        void RecordHit(std::size_t siteIdx, RE::Actor* target, const RE::HitData* hit);

        // 입력 장치 이벤트로 공격 버튼을 보낸다(실제 입력과 같은 싱크 경로). right=true면 오른손 공격(왼쪽 마우스에 묶인
        // "Right Attack/Block"), false면 왼손. value 1은 누름·누르는 중, 0은 뗌. heldSec는 누른 시간.
        // 보낸 이벤트 수를 돌려준다(장치 관리자나 사용자 이벤트 이름을 못 찾으면 0).
        int SendAttackButton(bool right, float value, float heldSec);
        // 지금 묶인 공격 키(장치, 코드)를 설명 문자열로(시험 기록용).
        std::string DescribeAttackBindings();
    }
}
