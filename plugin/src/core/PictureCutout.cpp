#include "core/PictureCutout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <utility>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr int kMinVisibleAlpha = 8;
        constexpr double kMinCovered = 0.012;   // 가장 가는 지팡이가 0.02쯤이다. 이보다 적게 채우면 칸이 비어 보인다
        constexpr double kBrightPart = 0.9;     // 밝은 쪽 10%의 경계를 물체의 밝기로 본다
        constexpr double kWantedLight = 120.0;  // 그 밝기를 여기까지 올리되
        constexpr double kMaxLighten = 1.8;     // 검은 장비가 회색이 되지 않게 이 배수를 넘기지 않는다
        constexpr double kLongShape = 0.45;     // 짧은 쪽으로 퍼진 정도가 긴 쪽의 이 비율보다 작으면 길쭉하다
        constexpr double kThinLift = 1.7;       // 가는 무기의 가장 어두운 곳에 곱하는 값
        // 긴 변의 제곱에서 물체가 차지하는 몫. 지팡이와 검은 kThinCover에 못 미치고, kWideCover를 넘으면 가늘지 않다. 그 사이는 고르게 잇는다.
        constexpr double kThinCover = 0.08;
        constexpr double kWideCover = 0.18;

        double Covered(const Picture& picture)
        {
            double covered = 0.0;
            for (std::size_t i = 3; i < picture.rgba.size(); i += 4) {
                covered += picture.rgba[i] / 255.0;
            }
            return covered;
        }

        // 보이는 것이 없는 가장자리를 잘라낸다. 모두 비었으면 크기가 0이다.
        Picture Trim(const Picture& source)
        {
            std::uint32_t left = source.width, top = source.height, right = 0, bottom = 0;
            for (std::uint32_t y = 0; y < source.height; ++y) {
                for (std::uint32_t x = 0; x < source.width; ++x) {
                    if (source.rgba[(static_cast<std::size_t>(source.width) * y + x) * 4 + 3] >= kMinVisibleAlpha) {
                        left = std::min(left, x);
                        right = std::max(right, x + 1);
                        top = std::min(top, y);
                        bottom = std::max(bottom, y + 1);
                    }
                }
            }
            if (left >= right) {
                return {};
            }
            Picture picture{ .width = right - left, .height = bottom - top, .rgba = {} };
            picture.rgba.reserve(static_cast<std::size_t>(picture.width) * picture.height * 4);
            for (std::uint32_t y = top; y < bottom; ++y) {
                const auto row = source.rgba.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(source.width) * y + left) * 4);
                picture.rgba.insert(picture.rgba.end(), row, row + static_cast<std::ptrdiff_t>(picture.width) * 4);
            }
            return picture;
        }

        // 한 방향으로 줄인다. 한 줄은 count개의 RGBA이고 칸 사이는 step, 줄 사이는 stride개다.
        std::vector<float> ShrinkAxis(const std::vector<float>& source, std::uint32_t count, std::uint32_t lines,
            std::size_t step, std::size_t stride, std::uint32_t target, std::size_t outStep, std::size_t outStride)
        {
            std::vector<float> out(static_cast<std::size_t>(target) * lines * 4);
            const double ratio = static_cast<double>(count) / target;
            for (std::uint32_t t = 0; t < target; ++t) {
                const double from = t * ratio;
                const double to = std::min<double>(count, from + ratio);
                for (auto s = static_cast<std::uint32_t>(from); s < count && s < to; ++s) {
                    const auto weight = static_cast<float>((std::min<double>(to, s + 1.0) - std::max<double>(from, s)) / ratio);
                    for (std::uint32_t line = 0; line < lines; ++line) {
                        const auto* in = &source[(line * stride + s * step) * 4];
                        auto* result = &out[(line * outStride + t * outStep) * 4];
                        for (int channel = 0; channel < 4; ++channel) {
                            result[channel] += in[channel] * weight;
                        }
                    }
                }
            }
            return out;
        }
    }

    std::vector<std::uint32_t> ChoosePictures(std::span<const std::uint32_t> shown, std::span<const std::uint32_t> owned, std::size_t limit)
    {
        std::vector<std::uint32_t> chosen;
        const auto add = [&](std::uint32_t form) {
            if (form != 0 && chosen.size() < limit && std::ranges::find(chosen, form) == chosen.end()) {
                chosen.push_back(form);
            }
        };
        for (const auto form : shown) {
            if (std::ranges::find(owned, form) != owned.end()) {
                add(form);
            }
        }
        std::ranges::for_each(owned, add);
        return chosen;
    }

    std::optional<Picture> CutOutPicture(std::span<const std::uint8_t> overBlack, std::span<const std::uint8_t> overWhite,
        std::uint32_t width, std::uint32_t height, std::uint32_t rowPitch)
    {
        const std::size_t needed = height == 0 ? 0 : static_cast<std::size_t>(rowPitch) * (height - 1) + width * 4ull;
        if (width == 0 || height == 0 || rowPitch < width * 4ull || overBlack.size() < needed || overWhite.size() < needed) {
            return std::nullopt;
        }

        Picture full{ .width = width, .height = height, .rgba = {} };
        full.rgba.resize(static_cast<std::size_t>(width) * height * 4);
        for (std::uint32_t y = 0; y < height; ++y) {
            const auto* black = &overBlack[static_cast<std::size_t>(rowPitch) * y];
            const auto* white = &overWhite[static_cast<std::size_t>(rowPitch) * y];
            auto* out = &full.rgba[static_cast<std::size_t>(width) * y * 4];
            for (std::uint32_t x = 0; x < width; ++x, black += 4, white += 4, out += 4) {
                // 바탕이 비쳐 보인 만큼이 투명도다. 유령 무기나 마법부여처럼 바탕에 빛만 더하는 곳은 다 비쳐 보이므로 빛의 밝기만큼은 남긴다.
                const int through = (white[0] - black[0]) + (white[1] - black[1]) + (white[2] - black[2]);
                const int glow = std::max({ black[0], black[1], black[2] });
                const int alpha = std::max(std::clamp(255 - (through + 1) / 3, 0, 255), glow);
                if (alpha < kMinVisibleAlpha) {
                    continue;
                }
                std::copy_n(black, 3, out);
                out[3] = static_cast<std::uint8_t>(alpha);
            }
        }
        auto picture = Trim(full);
        const double longest = std::max(picture.width, picture.height);
        if (Covered(picture) <= longest * longest * kMinCovered) {
            return std::nullopt;
        }
        return picture;
    }

    Picture LayDiagonally(Picture picture)
    {
        // 알파를 무게로 본 중심과 퍼짐. y는 아래로 자란다.
        double weight = 0.0, sumX = 0.0, sumY = 0.0, sumXX = 0.0, sumXY = 0.0, sumYY = 0.0;
        const auto alphaAt = [&](std::uint32_t x, std::uint32_t y) {
            return static_cast<double>(picture.rgba[(static_cast<std::size_t>(picture.width) * y + x) * 4 + 3]);
        };
        for (std::uint32_t y = 0; y < picture.height; ++y) {
            for (std::uint32_t x = 0; x < picture.width; ++x) {
                const double alpha = alphaAt(x, y);
                weight += alpha;
                sumX += alpha * x;
                sumY += alpha * y;
                sumXX += alpha * x * x;
                sumXY += alpha * x * y;
                sumYY += alpha * y * y;
            }
        }
        if (weight <= 0.0) {
            return picture;
        }
        const double middleX = sumX / weight, middleY = sumY / weight;
        const double spreadX = sumXX / weight - middleX * middleX;
        const double spreadY = sumYY / weight - middleY * middleY;
        const double lean = sumXY / weight - middleX * middleY;
        const double half = std::hypot((spreadX - spreadY) * 0.5, lean);
        const double longSpread = (spreadX + spreadY) * 0.5 + half;
        const double shortSpread = std::max((spreadX + spreadY) * 0.5 - half, 0.0);
        if (shortSpread >= longSpread * kLongShape * kLongShape) {
            return picture;
        }

        // 긴 방향의 각도(-90°~90°). 양수면 왼쪽 위에서 오른쪽 아래로 뻗었고, 음수면 위쪽 끝이 오른쪽에 있다.
        const double angle = 0.5 * std::atan2(2.0 * lean, spreadX - spreadY);
        const double turn = std::numbers::pi / 4.0 - (angle < 0.0 ? angle + std::numbers::pi : angle);
        const double cosine = std::cos(turn), sine = std::sin(turn);

        const auto reach = [&](double across, double along) {
            return static_cast<std::uint32_t>(std::ceil(across * std::abs(cosine) + along * std::abs(sine))) + 2;
        };
        Picture turned{ .width = reach(picture.width, picture.height), .height = reach(picture.height, picture.width), .rgba = {} };
        turned.rgba.resize(static_cast<std::size_t>(turned.width) * turned.height * 4);
        const double centerX = (picture.width - 1) * 0.5, centerY = (picture.height - 1) * 0.5;
        const double turnedX = (turned.width - 1) * 0.5, turnedY = (turned.height - 1) * 0.5;
        for (std::uint32_t y = 0; y < turned.height; ++y) {
            for (std::uint32_t x = 0; x < turned.width; ++x) {
                const double fromX = centerX + (x - turnedX) * cosine + (y - turnedY) * sine;
                const double fromY = centerY - (x - turnedX) * sine + (y - turnedY) * cosine;
                const double floorX = std::floor(fromX), floorY = std::floor(fromY);
                if (floorX < -1.0 || floorY < -1.0 || floorX >= picture.width || floorY >= picture.height) {
                    continue;
                }
                // 이웃 네 칸을 섞는다. 미리 곱한 색이라 가장자리에 다른 색이 배지 않는다.
                std::array<double, 4> mixed{};
                for (int corner = 0; corner < 4; ++corner) {
                    const auto sourceX = static_cast<std::int64_t>(floorX) + (corner & 1);
                    const auto sourceY = static_cast<std::int64_t>(floorY) + (corner >> 1);
                    if (sourceX < 0 || sourceY < 0 || sourceX >= picture.width || sourceY >= picture.height) {
                        continue;
                    }
                    const double share = ((corner & 1) ? fromX - floorX : 1.0 - (fromX - floorX)) *
                        ((corner >> 1) ? fromY - floorY : 1.0 - (fromY - floorY));
                    const auto* pixel = &picture.rgba[static_cast<std::size_t>(sourceY * picture.width + sourceX) * 4];
                    for (std::size_t channel = 0; channel < 4; ++channel) {
                        mixed[channel] += pixel[channel] * share;
                    }
                }
                std::ranges::transform(mixed, &turned.rgba[(static_cast<std::size_t>(turned.width) * y + x) * 4],
                    [](double value) { return static_cast<std::uint8_t>(std::lround(value)); });
            }
        }
        return Trim(turned);
    }

    void LightenPicture(Picture& picture)
    {
        std::array<std::size_t, 256> counts{};
        std::size_t total = 0;
        for (std::size_t i = 0; i + 3 < picture.rgba.size(); i += 4) {
            const auto* pixel = &picture.rgba[i];
            if (pixel[3] >= 128) {
                ++counts[static_cast<std::size_t>(0.2126 * pixel[0] + 0.7152 * pixel[1] + 0.0722 * pixel[2])];
                ++total;
            }
        }
        std::size_t light = 0;
        for (std::size_t seen = counts[0]; light < 255 && static_cast<double>(seen) < static_cast<double>(total) * kBrightPart; seen += counts[light]) {
            ++light;
        }
        const double gain = std::min(kWantedLight / static_cast<double>(std::max<std::size_t>(light, 1)), kMaxLighten);
        if (total == 0 || gain <= 1.0) {
            return;
        }
        for (std::size_t i = 0; i + 3 < picture.rgba.size(); i += 4) {
            auto* pixel = &picture.rgba[i];
            // 미리 곱한 색은 알파를 넘을 수 없다. 넘칠 만큼은 세 색을 함께 줄여 색조를 지킨다.
            const double room = static_cast<double>(pixel[3]) / std::max<int>(std::max({ pixel[0], pixel[1], pixel[2] }), 1);
            for (int channel = 0; channel < 3; ++channel) {
                pixel[channel] = static_cast<std::uint8_t>(std::lround(pixel[channel] * std::min(gain, room)));
            }
        }
    }

    void LiftThinPicture(Picture& picture)
    {
        const double longest = std::max(picture.width, picture.height);
        const double cover = Covered(picture) / std::max(longest * longest, 1.0);
        const double thin = std::clamp((kWideCover - cover) / (kWideCover - kThinCover), 0.0, 1.0);
        const double lift = std::lerp(1.0, kThinLift, thin);
        for (std::size_t i = 0; i + 3 < picture.rgba.size(); i += 4) {
            auto* pixel = &picture.rgba[i];
            // 어두운 곳은 lift배, 가장 밝은 곳은 그대로다. 그 사이의 밝기 순서가 남아 밝은 부분이 하얗게 뭉치지 않는다.
            const double bright = static_cast<double>(std::max({ pixel[0], pixel[1], pixel[2] })) / std::max<int>(pixel[3], 1);
            for (int channel = 0; channel < 3; ++channel) {
                pixel[channel] = static_cast<std::uint8_t>(std::lround(pixel[channel] * lift / (1.0 + bright * (lift - 1.0))));
            }
        }
    }

    Picture ShrinkPicture(const Picture& source, std::uint32_t maxSide)
    {
        const auto longest = std::max(source.width, source.height);
        if (maxSide == 0 || longest <= maxSide) {
            return source;
        }
        const auto scaled = [&](std::uint32_t side) {
            return std::max(1u, static_cast<std::uint32_t>(std::lround(static_cast<double>(side) * maxSide / longest)));
        };
        const std::uint32_t width = scaled(source.width);
        const std::uint32_t height = scaled(source.height);
        std::vector<float> pixels(source.rgba.begin(), source.rgba.end());
        pixels = ShrinkAxis(pixels, source.width, source.height, 1, source.width, width, 1, width);
        pixels = ShrinkAxis(pixels, source.height, width, width, 1, height, width, 1);

        Picture out{ .width = width, .height = height, .rgba = {} };
        out.rgba.resize(pixels.size());
        std::ranges::transform(pixels, out.rgba.begin(),
            [](float value) { return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0l, 255l)); });
        return out;
    }
}
