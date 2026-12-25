#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

// 켜 두는 버프(정신력 젬)를 켰을 때와 버프가 일할 때 화면에 보이는 것. 피해나 효과와 무관한 연출이다.
namespace SkyrimPoE::Core
{
    // 모델이 다 사라질 때까지의 시간. 모델과 같아야 한다(tools/vfx/build_vfx_nifs.py --check).
    inline constexpr float kAuraOnSec = 1.3f;
    inline constexpr float kMetaFlashSec = 0.45f;
    inline constexpr float kIronNovaSec = 2.4f;
    inline constexpr float kArcticBurstSec = 1.0f;
    inline constexpr float kRenewalSec = 1.5f;

    // 켤 때의 색과 소리. 순서는 SoundCue의 Aura*, 런타임의 모델 목록과 같다.
    enum class AuraTint : std::uint8_t { Silver, Blue, Cold, Fire, Lightning, Green, Plague, Gold, Elemental, Count };

    [[nodiscard]] constexpr std::optional<AuraTint> AuraTintOf(std::string_view gemId) noexcept
    {
        constexpr std::array<std::pair<std::string_view, AuraTint>, 12> kTints{ {
            { "gem.IronWard", AuraTint::Silver }, { "gem.ChargeRegulation", AuraTint::Silver },
            { "gem.Archmage", AuraTint::Blue }, { "gem.CastOnCriticalStrike", AuraTint::Blue },
            { "gem.ArcticArmour", AuraTint::Cold }, { "gem.HeraldOfIce", AuraTint::Cold },
            { "gem.HeraldOfAsh", AuraTint::Fire }, { "gem.HeraldOfThunder", AuraTint::Lightning },
            { "gem.CombatFrenzy", AuraTint::Green }, { "gem.HeraldOfPlague", AuraTint::Plague },
            { "gem.TimeOfNeed", AuraTint::Gold }, { "gem.CastOnElementalAilment", AuraTint::Elemental },
        } };
        for (const auto& [id, tint] : kTints) {
            if (id == gemId) return tint;
        }
        return std::nullopt;
    }

    // 몸을 도는 파편 묶음의 수. 조금이라도 모이면 하나, 가득 차면 셋이다.
    inline constexpr int kShardSets = 3;

    // 묶음마다의 자리. 늘 때마다 아래로, 그다음 바깥으로 넓어져 개수를 세지 않아도 얼마나 찼는지 보인다.
    // 눈높이까지 올리지 않는다. 1인칭에서 앞을 가린다.
    struct ShardPlace
    {
        float scale{};
        float lift{};  // 발밑에서 잰 높이
        float yaw{};
    };
    inline constexpr std::array<ShardPlace, kShardSets> kShardPlaces{ { { 1.0f, 0.0f, 0.0f }, { 0.92f, -14.0f, 2.1f }, { 1.3f, -26.0f, 4.2f } } };
    [[nodiscard]] inline int ShardSetsFor(double held, double most) noexcept
    {
        if (!(held > 0.0) || !(most > 0.0)) return 0;
        return static_cast<int>(std::clamp(std::ceil(held / most * kShardSets - 1e-6), 1.0, static_cast<double>(kShardSets)));
    }

    // 방출할 때 이만큼 차 있으면 센 소리를 낸다.
    [[nodiscard]] inline bool IsStrongRelease(double held, double most) noexcept { return most > 0.0 && held >= 0.8 * most; }

    struct LitBuff
    {
        std::uint64_t instanceId{};
        AuraTint tint{};
    };

    // 새로 켜진 버프를 가려 하나씩 보여 준다. 세이브를 불러왔을 때 이미 켜져 있던 버프는 보여 주지 않는다.
    class BuffSwitchWatch
    {
    public:
        static constexpr double kQuietSec = 2.0;  // 불러온 뒤 장비와 스탯이 자리 잡는 동안
        static constexpr double kApartSec = 0.3;  // 한꺼번에 켠 버프 사이의 간격

        // lit은 지금 켜져 있는 버프 전부다. 바뀌었을 때만 불러도 된다.
        void Observe(std::vector<LitBuff> lit)
        {
            if (quietSec_ <= 0.0) {
                for (const auto& buff : lit) {
                    const auto same = [&](const LitBuff& other) { return other.instanceId == buff.instanceId; };
                    // 같은 색은 한 번만 보인다. 두 번 겹쳐도 더 알 수 있는 것이 없다.
                    if (std::ranges::none_of(lit_, same) && std::ranges::find(waiting_, buff.tint) == waiting_.end()) {
                        waiting_.push_back(buff.tint);
                    }
                }
            }
            lit_ = std::move(lit);
        }

        // 게임 시간을 보내고, 지금 보여 줄 것이 있으면 돌려준다.
        [[nodiscard]] std::optional<AuraTint> Advance(double seconds)
        {
            quietSec_ = std::max(0.0, quietSec_ - seconds);
            apartSec_ = std::max(0.0, apartSec_ - seconds);
            if (waiting_.empty() || apartSec_ > 0.0) return std::nullopt;
            const auto next = waiting_.front();
            waiting_.erase(waiting_.begin());
            apartSec_ = kApartSec;
            return next;
        }

        void Reset() { *this = {}; }

    private:
        std::vector<LitBuff> lit_;
        std::vector<AuraTint> waiting_;
        double quietSec_ = kQuietSec;
        double apartSec_ = 0.0;
    };
}
