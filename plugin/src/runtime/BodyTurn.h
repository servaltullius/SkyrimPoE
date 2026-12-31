#pragma once

#include <cmath>

// 세계 좌표에서 몸을 기울이고 돌리는 회전
namespace SkyrimPoE::Runtime
{
    // 위쪽을 (x, y) 쪽으로 기울인다. 각도는 벡터의 길이가 1일 때의 값이다.
    inline RE::NiMatrix3 Tilt(float x, float y, float degrees)
    {
        RE::NiMatrix3 turn;
        const float size = std::hypot(x, y);
        if (!(size > 0.0f) || degrees == 0.0f) return turn;
        const float angle = RE::deg_to_rad(degrees * size);
        const float c = std::cos(angle), s = std::sin(angle);
        const float kx = -y / size, ky = x / size;
        turn.entry[0][0] = c + kx * kx * (1.0f - c);
        turn.entry[0][1] = turn.entry[1][0] = kx * ky * (1.0f - c);
        turn.entry[1][1] = c + ky * ky * (1.0f - c);
        turn.entry[0][2] = ky * s;
        turn.entry[2][0] = -ky * s;
        turn.entry[1][2] = -kx * s;
        turn.entry[2][1] = kx * s;
        turn.entry[2][2] = c;
        return turn;
    }

    // 위아래 축으로 돌린다.
    inline RE::NiMatrix3 Turn(float degrees)
    {
        RE::NiMatrix3 turn;
        const float angle = RE::deg_to_rad(degrees);
        turn.entry[0][0] = turn.entry[1][1] = std::cos(angle);
        turn.entry[1][0] = std::sin(angle);
        turn.entry[0][1] = -turn.entry[1][0];
        return turn;
    }
}
