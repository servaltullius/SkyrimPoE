#include "p5_item_test_data.h"

#include "core/GemTransaction.h"
#include "core/Gen1ItemRoll.h"
#include "core/Gen1ItemStats.h"

#include <random>

using namespace SkyrimPoE::Tests::P5;

namespace
{
    const Gen1ItemPack& CraftingPack()
    {
        static const auto pack = [] {
            Gen1ItemPack value;
            std::string error;
            if (!value.LoadFromFile(std::filesystem::path(POE_TEST_DATA_DIR) / "packs" / "gen1" / "items.json", &error)) {
                throw std::runtime_error(error);
            }
            return value;
        }();
        return pack;
    }

    GemInstance GemWithSockets(std::uint8_t sockets)
    {
        GemInstance gem;
        gem.instanceId = 1;
        gem.gemId = "gem.Fireball";
        gem.socketCount = sockets;
        return gem;
    }
}

POE_TEST("P5-3 untracked equipment gets the level-curve base, exile item level and rolled implicits on its first currency")
{
    const auto& pack = CraftingPack();
    for (const std::uint32_t level : { 1u, 10u, 40u }) {
        std::mt19937_64 rng(level);
        const auto record = MakeGen1UntrackedRecord(pack, Gen1ItemFamily::OneHandMelee, std::nullopt, level, rng);
        const auto* expected = SelectGen1UntrackedBase(pack, Gen1ItemFamily::OneHandMelee, std::nullopt, level);
        POE_CHECK(record && expected && record->baseId == expected->id);
        POE_CHECK(record->itemLevel == level && record->rarity == Gen1Rarity::Normal && record->affixes.empty());
        POE_CHECK(record->itemClass == Gen1ItemClass::Equipment && record->uniqueId.empty());
        POE_CHECK(ValidateGen1ItemRecord(*record) && ValidateGen1ItemAgainstPack(pack, *record));
    }
    // 방어구는 같은 방어 유형의 곡선 베이스를 고른다.
    std::mt19937_64 rng(7);
    const auto body = MakeGen1UntrackedRecord(pack, Gen1ItemFamily::Body, Gen1Defence::Heavy, 20, rng);
    const auto* bodyBase = SelectGen1UntrackedBase(pack, Gen1ItemFamily::Body, Gen1Defence::Heavy, 20);
    POE_CHECK(body && bodyBase && body->baseId == bodyBase->id);
    // 곡선이 없는 계열·유형이면 기록을 만들지 않는다.
    POE_CHECK(!MakeGen1UntrackedRecord(pack, Gen1ItemFamily::Body, std::nullopt, 20, rng));
    // 장신구·벨트·주얼은 곡선이 없어 감정해야만 PoE 장비가 된다(검수 지적: 높은 요구 레벨 베이스로 기록이 생기던 것).
    for (const auto family : { Gen1ItemFamily::Amulet, Gen1ItemFamily::Ring, Gen1ItemFamily::Belt, Gen1ItemFamily::Jewel }) {
        POE_CHECK(!MakeGen1UntrackedRecord(pack, family, std::nullopt, 40, rng));
    }

    // 같은 시드면 감정과 같은 방식으로 implicit을 굴려 결과가 같다(난수 순서 고정).
    std::mt19937_64 a(99);
    std::mt19937_64 b(99);
    POE_CHECK(MakeGen1UntrackedRecord(pack, Gen1ItemFamily::Body, Gen1Defence::Light, 30, a) ==
              MakeGen1UntrackedRecord(pack, Gen1ItemFamily::Body, Gen1Defence::Light, 30, b));
}

POE_TEST("P5-3 generation-one Jeweller's Orbs raise support sockets to 3, 4 and 5 and refuse the 4.7 targets")
{
    using R = Gen1JewellerResult;
    const Gen1JewellerTarget spell{ .kind = GemKind::Spell };

    // 2칸 새 젬: 하위 → 3, 그 뒤 상위 → 4, 완벽 → 5. 건너뛰어도(2 → 5) 된다.
    auto gem = GemWithSockets(2);
    POE_CHECK(ApplyGen1Jeweller(gem, spell, 3) == R::Applied && gem.socketCount == 3);
    POE_CHECK(ApplyGen1Jeweller(gem, spell, 4) == R::Applied && gem.socketCount == 4);
    POE_CHECK(ApplyGen1Jeweller(gem, spell, 5) == R::Applied && gem.socketCount == 5);
    auto skip = GemWithSockets(2);
    POE_CHECK(ApplyGen1Jeweller(skip, spell, 5) == R::Applied && skip.socketCount == 5);

    // 이미 그 수 이상이면 거절하고 줄이지 않는다.
    auto four = GemWithSockets(4);
    POE_CHECK(ApplyGen1Jeweller(four, spell, 3) == R::AlreadyAtLeast && four.socketCount == 4);
    POE_CHECK(ApplyGen1Jeweller(four, spell, 4) == R::AlreadyAtLeast && four.socketCount == 4);

    // 판정만 하면 바꾸지 않는다.
    auto preview = GemWithSockets(2);
    POE_CHECK(ApplyGen1Jeweller(preview, spell, 4, true) == R::Applied && preview.socketCount == 2);

    // 오라·전령·메타(발동)·공격·파워 루트 젬은 받는다(세대 0의 오라·전령 거절은 쓰지 않음).
    for (const auto kind : { GemKind::Aura, GemKind::Herald, GemKind::Trigger, GemKind::AttackMelee, GemKind::Guard, GemKind::Power }) {
        auto root = GemWithSockets(2);
        POE_CHECK(ApplyGen1Jeweller(root, { .kind = kind }, 3) == R::Applied && root.socketCount == 3);
    }

    // 거절: 보조 젬, 메타에 담긴 주문·원본 주문, 아이템 부여 스킬, 모르는 젬, 쥬얼러가 아닌 값. 모두 그대로 둔다.
    const std::pair<Gen1JewellerTarget, R> refusals[]{
        { { .kind = GemKind::Support }, R::SupportGem },
        { { .kind = GemKind::Spell, .insideMeta = true }, R::InsideMeta },
        { Gen1JewellerTarget::Socketed(GemKind::Power), R::InsideMeta },
        { Gen1JewellerTarget::Socketed(GemKind::Spell), R::InsideMeta },
        { Gen1JewellerTarget::Socketed(GemKind::AttackBow), R::InsideMeta },
        { Gen1JewellerTarget::Socketed(GemKind::Support), R::SupportGem },
        { { .kind = GemKind::Spell, .itemGranted = true }, R::ItemGranted },
        { { .kind = GemKind::Unknown }, R::UnknownGem },
    };
    for (const auto& [target, expected] : refusals) {
        auto refused = GemWithSockets(2);
        POE_CHECK(ApplyGen1Jeweller(refused, target, 3, true) == expected && refused.socketCount == 2);
        POE_CHECK(ApplyGen1Jeweller(refused, target, 3) == expected && refused.socketCount == 2);
        POE_CHECK(!Gen1JewellerResultText(expected).empty());
    }
    for (const std::uint8_t bad : { std::uint8_t{ 0 }, std::uint8_t{ 2 }, std::uint8_t{ 6 } }) {
        auto refused = GemWithSockets(2);
        POE_CHECK(ApplyGen1Jeweller(refused, spell, bad) == R::InvalidCurrency && refused.socketCount == 2);
    }

    // 팩의 세 쥬얼러는 3·4·5칸을 준다.
    const auto& pack = CraftingPack();
    const std::pair<const char*, std::uint8_t> orbs[]{
        { "currency.LesserJeweller", 3 }, { "currency.GreaterJeweller", 4 }, { "currency.PerfectJeweller", 5 } };
    for (const auto& [id, sockets] : orbs) {
        const auto* currency = pack.FindCurrency(id);
        POE_CHECK(currency && currency->action == Gen1CurrencyAction::Jeweller && currency->targetSockets == sockets);
    }
}

POE_TEST("P5-3 a Spirit affix on generation-one equipment becomes a global Spirit line")
{
    const auto& pack = CraftingPack();
    const auto* affix = pack.FindAffix("affix.IncreasedSpirit1");
    POE_CHECK(affix && affix->lines.size() == 1);
    std::mt19937_64 rng(3);
    auto body = MakeGen1UntrackedRecord(pack, Gen1ItemFamily::Body, Gen1Defence::Heavy, 20, rng);
    POE_CHECK(body.has_value());
    body->rarity = Gen1Rarity::Magic;
    body->affixes.push_back({ "affix.IncreasedSpirit1", Gen1AffixType::Prefix, { 31 } });
    const auto stats = ComputeGen1ItemStats(pack, { Gen1ItemFamily::Body, Gen1Defence::Heavy }, 20, &*body);
    POE_CHECK(stats && stats->global.flatSpirit == 31.0);
}
