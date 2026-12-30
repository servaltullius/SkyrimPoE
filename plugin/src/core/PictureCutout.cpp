#include "core/PictureCutout.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace SkyrimPoE::Core
{
    namespace
    {
        constexpr int kMinVisibleAlpha = 8;
        constexpr double kMinCovered = 0.012;   // 가장 가는 지팡이가 0.02쯤이다. 이보다 적게 채우면 칸이 비어 보인다
        constexpr double kBrightPart = 0.9;     // 밝은 쪽 10%의 경계를 물체의 밝기로 본다
        constexpr double kWantedLight = 120.0;  // 그 밝기를 여기까지 올리되
        constexpr double kMaxLighten = 1.8;     // 검은 장비가 회색이 되지 않게 이 배수를 넘기지 않는다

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

        std::vector<std::uint8_t> full(static_cast<std::size_t>(width) * height * 4);
        std::uint32_t left = width, top = height, right = 0, bottom = 0;
        double covered = 0.0;
        for (std::uint32_t y = 0; y < height; ++y) {
            const auto* black = &overBlack[static_cast<std::size_t>(rowPitch) * y];
            const auto* white = &overWhite[static_cast<std::size_t>(rowPitch) * y];
            auto* out = &full[static_cast<std::size_t>(width) * y * 4];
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
                covered += alpha / 255.0;
                left = std::min(left, x);
                right = std::max(right, x + 1);
                top = std::min(top, y);
                bottom = std::max(bottom, y + 1);
            }
        }
        const double longest = std::max(left < right ? right - left : 0u, top < bottom ? bottom - top : 0u);
        if (covered <= longest * longest * kMinCovered) {
            return std::nullopt;
        }

        Picture picture{ .width = right - left, .height = bottom - top, .rgba = {} };
        picture.rgba.reserve(static_cast<std::size_t>(picture.width) * picture.height * 4);
        for (std::uint32_t y = top; y < bottom; ++y) {
            const auto row = full.begin() + static_cast<std::ptrdiff_t>((static_cast<std::size_t>(width) * y + left) * 4);
            picture.rgba.insert(picture.rgba.end(), row, row + static_cast<std::ptrdiff_t>(picture.width) * 4);
        }
        return picture;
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
