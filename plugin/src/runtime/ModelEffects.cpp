#include "PCH.h"
#include "runtime/ModelEffects.h"

#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

namespace SkyrimPoE::Runtime::ModelEffects
{
    namespace
    {
        // Hold가 멈춘 뒤 남아 있는 시간. 저장된 이펙트도 이만큼만 이어진다.
        constexpr float kLeaseSec = 0.4f;
        // BSTempEffectParticle::Spawn의 flags. 끄면 같은 모델이 이미 떠 있을 때 빈 이펙트를 만들고도 성공으로 돌려준다.
        constexpr std::uint32_t kCloneModel = 1u << 1;

        struct Held
        {
            const char* model{};
            RE::NiPointer<RE::BSTempEffectParticle> effect;
        };
        using Key = std::pair<Owner, std::uint64_t>;

        // 몸을 따라가는 한 번짜리 연출
        struct Worn
        {
            RE::NiPointer<RE::BSTempEffectParticle> effect;
            float height{};
        };

        // 게임이 끝날 때 엔진 객체를 뒤늦게 지우지 않도록 해제하지 않는다.
        std::map<Key, Held>& Effects()
        {
            static auto& effects = *new std::map<Key, Held>;
            return effects;
        }
        std::vector<Worn>& WornEffects()
        {
            static auto& effects = *new std::vector<Worn>;
            return effects;
        }

        // 읽어 둔 원본을 붙들어 엔진이 늘 복제본을 띄우게 한다. 놓으면 첫 이펙트가 원본을 그대로 써서,
        // 겹쳐 뜨는 복제본이 그 이펙트의 지나간 재생 시각에서 시작한다. 읽지 못했으면 거짓이다.
        bool KeepMaster(const char* model)
        {
            static std::mutex mutex;
            static auto& masters = *new std::map<std::string, RE::NiPointer<RE::NiNode>>;
            RE::NiPointer<RE::NiNode> master;
            if (RE::BSModelDB::Demand(model, master, {}) != RE::BSResource::ErrorCode::kNone || !master) return false;
            std::scoped_lock lock(mutex);
            masters.insert_or_assign(model, std::move(master));
            return true;
        }

        // 이펙트가 보이지 않는 까닭을 로그로 남긴다. 매 장 부르는 자리라 모델마다 한 번만 적는다.
        void Complain(const char* model, std::string_view why)
        {
            static std::mutex mutex;
            static auto& told = *new std::set<std::string>;
            std::scoped_lock lock(mutex);
            if (told.insert(model).second) SKSE::log::warn("이펙트 {}: {}", model, why);
        }

        // 엔진 목록에서 빠져 우리 참조만 남았으면 끝난 이펙트다.
        bool Ended(const RE::NiPointer<RE::BSTempEffectParticle>& effect) { return !effect || effect->GetRefCount() <= 1; }

        // 모델을 다 읽기 전이면 엔진이 앞의 값으로 띄우고, 뒤에는 떠 있는 모델을 직접 옮긴다.
        template <class F>
        void Place(RE::BSTempEffectParticle& effect, F&& change)
        {
            change(effect.particleEffectTransform);
            auto* node = effect.particleObject.get();
            if (!node) return;
            // 엔진은 화면 밖의 이펙트를 갱신하지 않는다. 그대로 두면 화면 밖에서 태어난 것은 그 자리에 멈춰 화면으로 들어오지 못한다.
            // 지난번에 옮긴 자리가 아직 반영되지 않았으면 직접 갱신한다.
            const bool stuck = node->world.translate.GetDistance(node->local.translate) > 1.0f;
            change(node->local);
            if (stuck) {
                RE::NiUpdateData data{};
                node->Update(data);
            }
        }

        // forward의 길이가 없으면 돌리지 않는다.
        RE::NiMatrix3 Facing(const RE::NiPoint3& forward, const Core::FloorNormal& up = {})
        {
            RE::NiMatrix3 facing;
            if (const float length = std::hypot(forward.x, forward.y); std::isfinite(length) && length > 1e-3f) {
                const auto turned = Core::ModelFacing(forward.x / length, forward.y / length, up);
                for (std::size_t row = 0; row < 3; ++row) {
                    for (std::size_t column = 0; column < 3; ++column) facing.entry[row][column] = turned[row][column];
                }
            }
            return facing;
        }

        RE::BSTempEffectParticle* Spawn(const char* model, const RE::NiPoint3& at, float scale, float seconds, const RE::NiMatrix3& turned)
        {
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* cell = player && player->Is3DLoaded() ? player->GetParentCell() : nullptr;
            if (!cell || !std::isfinite(scale) || scale <= 0.0f || !std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) return nullptr;
            if (!KeepMaster(model)) {
                Complain(model, "모델을 읽지 못함");
                return nullptr;
            }
            // NiPoint3를 받는 쪽은 회전이 아니라 법선이라 영벡터를 주면 모델이 점으로 찌그러진다. 행렬을 받는 쪽을 쓴다.
            auto* effect = RE::BSTempEffectParticle::Spawn(cell, seconds, model, turned, at, scale, kCloneModel, nullptr);
            if (!effect) Complain(model, "엔진이 이펙트를 만들지 않음");
            return effect;
        }
    }

    RE::NiPoint3 BodyCenter(const RE::Actor& actor)
    {
        const auto chest = actor.GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, ChestHeight(actor) };
        const auto* root = actor.Is3DLoaded() ? actor.Get3D(false) : nullptr;
        const auto* race = actor.GetRace();
        const auto* parts = race ? race->bodyPartData : nullptr;
        const auto* torso = parts ? parts->parts[RE::BGSBodyPartDefs::LIMB_ENUM::kTorso] : nullptr;
        if (!root || !torso || torso->targetName.empty()) return chest;
        const auto* bone = const_cast<RE::NiAVObject*>(root)->GetObjectByName(torso->targetName);
        if (!bone) return chest;
        // 막 불러온 몸의 뼈는 아직 원점에 있다.
        const auto at = bone->world.translate;
        return at.GetDistance(chest) < 400.0f * std::max(1.0f, actor.GetScale()) ? at : chest;
    }

    RE::NiPoint3 BodyFeet(const RE::Actor& actor)
    {
        const auto center = BodyCenter(actor);
        return { center.x, center.y, actor.GetPosition().z };
    }

    bool Play(const char* model, const RE::NiPoint3& at, float scale, float seconds, const RE::NiPoint3& forward,
        const Core::FloorNormal& up)
    {
        return Spawn(model, at, scale, seconds, Facing(forward, up)) != nullptr;
    }

    bool PlayAlong(const char* model, const RE::NiPoint3& from, const RE::NiPoint3& to, float length, float seconds, float roll)
    {
        const auto delta = to - from;
        const auto turned = Core::ModelAlong(delta.x, delta.y, delta.z, roll);
        if (!turned || !(length > 0.0f)) return false;
        RE::NiMatrix3 matrix;
        for (std::size_t row = 0; row < 3; ++row) {
            for (std::size_t column = 0; column < 3; ++column) matrix.entry[row][column] = (*turned)[row][column];
        }
        return Spawn(model, from, delta.Length() / length, seconds, matrix) != nullptr;
    }

    bool PlayOnPlayer(const char* model, float height, float scale, float seconds, const RE::NiPoint3& forward)
    {
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player) return false;
        auto* effect = Spawn(model, player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, height }, scale, seconds, Facing(forward));
        if (effect) WornEffects().push_back({ RE::NiPointer<RE::BSTempEffectParticle>(effect), height });
        return effect != nullptr;
    }

    void Update()
    {
        auto& worn = WornEffects();
        std::erase_if(worn, [](const Worn& one) { return Ended(one.effect); });
        const auto* player = RE::PlayerCharacter::GetSingleton();
        if (worn.empty() || !player || !player->Is3DLoaded()) return;
        for (const auto& [effect, height] : worn) {
            const auto at = player->GetPosition() + RE::NiPoint3{ 0.0f, 0.0f, height };
            Place(*effect, [&](RE::NiTransform& to) { to.translate = at; });
        }
    }

    void Hold(Owner owner, std::uint64_t id, const char* model, const RE::NiPoint3& at, float scale, float yaw,
        const Core::FloorNormal& up)
    {
        auto& effects = Effects();
        const Key key{ owner, id };
        const RE::NiPoint3 forward{ -std::sin(yaw), std::cos(yaw), 0.0f };
        auto it = effects.find(key);
        if (it != effects.end() && (Ended(it->second.effect) || it->second.model != model)) {
            if (const auto& gone = it->second.effect; gone && it->second.model == model && gone->age < gone->lifetime)
                Complain(model, "붙들고 있는데 엔진이 먼저 거둠");
            effects.erase(it);
            it = effects.end();
        }
        if (it == effects.end()) {
            std::erase_if(effects, [](const auto& entry) { return Ended(entry.second.effect); });
            auto* effect = Spawn(model, at, scale, kLeaseSec, Facing(forward, up));
            if (effect) effects.emplace(key, Held{ model, RE::NiPointer<RE::BSTempEffectParticle>(effect) });
            return;
        }
        auto& effect = *it->second.effect;
        effect.lifetime = effect.age + kLeaseSec;
        const auto facing = Facing(forward, up);
        Place(effect, [&](RE::NiTransform& to) {
            to.rotate = facing;
            to.translate = at;
            to.scale = scale;
        });
    }

    void MoveForDraw(Owner owner, std::uint64_t id, const RE::NiPoint3& at)
    {
        const auto& effects = Effects();
        const auto it = effects.find(Key{ owner, id });
        auto* node = it == effects.end() || Ended(it->second.effect) ? nullptr : it->second.effect->particleObject.get();
        if (!node) return;
        node->local.translate = at;
        // 이번 장의 세계 자리는 이미 계산됐으므로 바로 갱신해야 그려진다.
        RE::NiUpdateData data{};
        node->Update(data);
    }

    void Drop(Owner owner, std::uint64_t id)
    {
        auto& effects = Effects();
        const auto it = effects.find(Key{ owner, id });
        if (it == effects.end()) return;
        if (!Ended(it->second.effect)) it->second.effect->lifetime = it->second.effect->age;
        effects.erase(it);
    }
}
