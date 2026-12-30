#include "test_harness.h"

#include "core/PictureCutout.h"

#include <array>
#include <numbers>

using namespace SkyrimPoE::Core;

namespace
{
    // 바탕 위에 알파 a, 미리 곱하지 않은 색 c를 얹은 값
    std::uint8_t Over(double c, double a, double background)
    {
        return static_cast<std::uint8_t>(c * a + background * (1.0 - a) + 0.5);
    }

    struct Shot
    {
        static constexpr std::uint32_t kWidth = 8, kHeight = 6, kPitch = kWidth * 4 + 16;
        std::vector<std::uint8_t> black = std::vector<std::uint8_t>(kPitch * kHeight, 0);
        std::vector<std::uint8_t> white = std::vector<std::uint8_t>(kPitch * kHeight, 255);

        void Put(std::uint32_t x, std::uint32_t y, std::array<double, 3> color, double alpha)
        {
            for (int channel = 0; channel < 3; ++channel) {
                black[y * kPitch + x * 4 + channel] = Over(color[channel], alpha, 0.0);
                white[y * kPitch + x * 4 + channel] = Over(color[channel], alpha, 255.0);
            }
        }
        [[nodiscard]] std::optional<Picture> Cut() const { return CutOutPicture(black, white, kWidth, kHeight, kPitch); }
    };
}

POE_TEST("An item drawn over black and white is cut out with its own transparency")
{
    Shot shot;
    shot.Put(2, 1, { 200, 100, 50 }, 1.0);
    shot.Put(5, 3, { 200, 100, 50 }, 0.5);
    const auto picture = shot.Cut();
    POE_CHECK(picture.has_value());
    POE_CHECK(picture->width == 4 && picture->height == 3);  // 물체가 있는 곳만 남는다
    const auto pixel = [&](std::uint32_t x, std::uint32_t y, int channel) {
        return static_cast<int>(picture->rgba[(y * picture->width + x) * 4 + channel]);
    };
    POE_CHECK(pixel(0, 0, 0) == 200 && pixel(0, 0, 1) == 100 && pixel(0, 0, 2) == 50 && pixel(0, 0, 3) == 255);
    POE_CHECK(std::abs(pixel(3, 2, 3) - 128) <= 1 && std::abs(pixel(3, 2, 0) - 100) <= 1);
    POE_CHECK(pixel(1, 1, 3) == 0);
}

POE_TEST("Light that an item only adds to the background stays visible")
{
    Shot shot;
    // 빛은 검은 바탕에 제 색을 더하고, 흰 바탕은 이미 가장 밝아 그대로다.
    const std::array<std::uint8_t, 3> light{ 40, 90, 160 };
    std::ranges::copy(light, shot.black.begin() + 2 * Shot::kPitch + 3 * 4);
    const auto picture = shot.Cut();
    POE_CHECK(picture.has_value());
    POE_CHECK(picture->width == 1 && picture->height == 1);
    POE_CHECK(picture->rgba == (std::vector<std::uint8_t>{ 40, 90, 160, 160 }));  // 어두운 칸에서는 제 색 그대로 보인다
}

POE_TEST("A shot that shows nothing, or only a few faint specks, gives no picture")
{
    POE_CHECK(!Shot{}.Cut().has_value());
    Shot ghost;
    ghost.Put(0, 0, { 90, 200, 220 }, 0.1);
    ghost.Put(7, 5, { 90, 200, 220 }, 0.1);
    POE_CHECK(!ghost.Cut().has_value());  // 종류별 그림이 대신 나온다
    POE_CHECK(!CutOutPicture({}, {}, 4, 4, 16).has_value());
}

POE_TEST("A dark item is lit up without changing its hue, and a bright one is left alone")
{
    const auto plain = [](std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
        Picture picture{ .width = 20, .height = 10, .rgba = {} };
        for (int i = 0; i < 200; ++i) {
            picture.rgba.insert(picture.rgba.end(), { red, green, blue, 255 });
        }
        return picture;
    };
    auto dark = plain(60, 40, 20);
    dark.rgba[0] = 90, dark.rgba[1] = 60, dark.rgba[2] = 30, dark.rgba[3] = 100;  // 비치는 가장자리
    LightenPicture(dark);
    POE_CHECK(dark.rgba[4] > 90 && dark.rgba[4] <= 120);
    POE_CHECK(std::abs(dark.rgba[4] * 2 - dark.rgba[5] * 3) <= 3 && std::abs(dark.rgba[5] - dark.rgba[6] * 2) <= 2);
    POE_CHECK(dark.rgba[3] == 100 && dark.rgba[7] == 255);
    POE_CHECK(dark.rgba[0] == 100 && dark.rgba[1] == 67 && dark.rgba[2] == 33);  // 알파를 미리 곱한 색은 색조를 지킨 채 알파까지만 밝아진다

    auto middle = plain(100, 100, 100);
    LightenPicture(middle);
    POE_CHECK(middle.rgba[0] == 120);

    auto bright = plain(200, 190, 180);
    LightenPicture(bright);
    POE_CHECK(bright.rgba == plain(200, 190, 180).rgba);

    auto black = plain(0, 0, 0);
    LightenPicture(black);
    POE_CHECK(black.rgba == plain(0, 0, 0).rgba);
}

namespace
{
    // 가운데를 지나는 막대. (dx, dy)는 막대가 뻗은 방향이고, 위쪽 끝의 4분의 1은 파란색, 나머지는 붉은색이다.
    Picture Rod(std::uint32_t side, double length, double thickness, double dx, double dy)
    {
        Picture picture{ .width = side, .height = side, .rgba = std::vector<std::uint8_t>(side * side * 4ull, 0) };
        const double size = std::hypot(dx, dy), middle = (side - 1) * 0.5;
        for (std::uint32_t y = 0; y < side; ++y) {
            for (std::uint32_t x = 0; x < side; ++x) {
                const double along = ((x - middle) * dx + (y - middle) * dy) / size;
                const double across = ((x - middle) * dy - (y - middle) * dx) / size;
                if (std::abs(along) <= length * 0.5 && std::abs(across) <= thickness * 0.5) {
                    auto* pixel = &picture.rgba[(y * side + x) * 4ull];
                    pixel[along * (dy > 0.0 ? 1.0 : -1.0) < -length * 0.25 ? 2 : 0] = 200;
                    pixel[3] = 255;
                }
            }
        }
        return picture;
    }

    double AlphaSum(const Picture& picture)
    {
        double sum = 0.0;
        for (std::size_t i = 3; i < picture.rgba.size(); i += 4) {
            sum += picture.rgba[i];
        }
        return sum;
    }

    // 파란 끝이 그림의 어느 구석에 있는지: 왼쪽이면 x가, 위쪽이면 y가 0.5보다 작다.
    std::array<double, 2> BlueEnd(const Picture& picture)
    {
        double sum = 0.0, sumX = 0.0, sumY = 0.0;
        for (std::uint32_t y = 0; y < picture.height; ++y) {
            for (std::uint32_t x = 0; x < picture.width; ++x) {
                const double blue = picture.rgba[(static_cast<std::size_t>(picture.width) * y + x) * 4 + 2];
                sum += blue, sumX += blue * x, sumY += blue * y;
            }
        }
        return { sumX / sum / picture.width, sumY / sum / picture.height };
    }
}

POE_TEST("A long weapon is laid with its upper end at the top left, without being stretched or cut")
{
    // 곧게 선 것과 조금 기운 것, 이미 왼쪽 위로 누운 것, 오른쪽 위로 누운 것, 거의 옆으로 누운 것
    for (const double dx : { 0.0, 0.1, -0.1, 0.6, 1.0, -0.6, -1.0, 9.0, -9.0 }) {
        const auto rod = Rod(160, 120.0, 8.0, dx, 1.0);
        const auto laid = LayDiagonally(rod);
        const double side = (120.0 + 8.0) / std::numbers::sqrt2;
        POE_CHECK(std::abs(laid.width - side) <= 4.0 && std::abs(laid.height - side) <= 4.0);
        POE_CHECK(std::abs(AlphaSum(laid) / AlphaSum(rod) - 1.0) < 0.02);
        const auto [x, y] = BlueEnd(laid);
        POE_CHECK(x < 0.3 && y < 0.3);
    }
}

POE_TEST("A weapon that is not long, or a picture without anything in it, is not turned")
{
    const auto broad = Rod(80, 60.0, 40.0, 0.0, 1.0);
    POE_CHECK(LayDiagonally(broad).rgba == broad.rgba);
    const Picture empty{ .width = 4, .height = 4, .rgba = std::vector<std::uint8_t>(64, 0) };
    POE_CHECK(LayDiagonally(empty).rgba == empty.rgba);
}

POE_TEST("The dark parts of a thin item are lifted while its highlights stay apart")
{
    // 폭이 width이고 높이가 100인 막대. 위에서부터 어두운 곳, 밝은 곳, 가장 밝은 곳이다.
    const auto lifted = [](std::uint32_t width) {
        Picture picture{ .width = width, .height = 100, .rgba = {} };
        for (std::uint32_t y = 0; y < 100; ++y) {
            for (std::uint32_t x = 0; x < width; ++x) {
                const std::uint8_t value = y < 90 ? 54 : y < 95 ? 162 : 216;
                picture.rgba.insert(picture.rgba.end(), { value, static_cast<std::uint8_t>(value / 2), 0, 255 });
            }
        }
        LiftThinPicture(picture);
        const auto at = [&](std::uint32_t y, int channel) { return static_cast<int>(picture.rgba[y * width * 4ull + channel]); };
        POE_CHECK(std::abs(at(0, 0) - at(0, 1) * 2) <= 1 && at(0, 2) == 0 && at(0, 3) == 255);  // 색조와 투명도는 그대로다
        return std::array{ at(0, 0), at(92, 0), at(99, 0) };
    };
    POE_CHECK((lifted(60) == std::array{ 54, 162, 216 }));
    POE_CHECK((lifted(5) == std::array{ 80, 191, 231 }));
    const auto between = lifted(13);
    POE_CHECK(between[0] > 54 && between[0] < 80);

    Picture edge{ .width = 1, .height = 40, .rgba = {} };
    for (int i = 0; i < 40; ++i) {
        edge.rgba.insert(edge.rgba.end(), { 100, 40, 0, 100 });
    }
    LiftThinPicture(edge);
    POE_CHECK(edge.rgba[0] == 100 && edge.rgba[1] == 40);  // 알파를 미리 곱한 색은 알파를 넘지 않는다
}

POE_TEST("Items on screen get a picture even when the player owns more than the limit")
{
    std::vector<std::uint32_t> owned;
    for (std::uint32_t form = 1; form <= 200; ++form) {
        owned.push_back(form);
    }
    const std::vector<std::uint32_t> shown{ 150, 199, 150, 3, 999, 0 };  // 겹친 것, 가지지 않은 것, 빈 값이 섞여 있다
    const auto chosen = ChoosePictures(shown, owned, 6);
    POE_CHECK((chosen == std::vector<std::uint32_t>{ 150, 199, 3, 1, 2, 4 }));
    POE_CHECK((ChoosePictures({}, std::vector<std::uint32_t>{ 7, 0, 7, 8 }, 6) == std::vector<std::uint32_t>{ 7, 8 }));
}

POE_TEST("Shrinking keeps the aspect ratio and the average colour")
{
    Picture source{ .width = 90, .height = 30, .rgba = std::vector<std::uint8_t>(90 * 30 * 4, 0) };
    for (std::size_t i = 0; i < source.rgba.size(); i += 4) {
        const bool even = i / 4 % 90 % 2 == 0;
        source.rgba[i] = even ? 200 : 100;
        source.rgba[i + 3] = 255;
    }
    const auto small = ShrinkPicture(source, 40);
    POE_CHECK(small.width == 40 && small.height == 13);
    double sum = 0.0;
    for (std::size_t i = 0; i < small.rgba.size(); i += 4) {
        sum += small.rgba[i];
        POE_CHECK(small.rgba[i + 3] == 255);
    }
    POE_CHECK(std::abs(sum / (40.0 * 13.0) - 150.0) < 1.0);
    POE_CHECK(ShrinkPicture(source, 200).width == 90);
}
