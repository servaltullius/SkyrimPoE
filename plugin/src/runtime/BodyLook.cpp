#include "PCH.h"
#include "core/Types.h"
#include "runtime/BodyLook.h"

#include <array>
#include <map>
#include <mutex>

namespace SkyrimPoE::Runtime::BodyLook
{
    namespace
    {
        using Key = std::pair<RE::FormID, Look>;

        std::mutex g_mutex;
        std::map<Key, float> g_wanted;

        struct Flash
        {
            RE::Color color;
            float fadeSec{}, edge{}, fill{}, scale{};
        };

        // 기본 게임의 치유 셰이더에서 섞는 방식만 가져온다. 입자와 소리는 쓰지 않는다. 플러그인 레코드가 아니라 처음 쓸 때 만든다.
        RE::TESEffectShader* Make(const Flash& flash)
        {
            constexpr RE::FormID kHeal = 0x00012FD9;
            const auto* source = RE::TESForm::LookupByID<RE::TESEffectShader>(kHeal);
            auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::TESEffectShader>();
            auto* made = source && factory ? factory->Create() : nullptr;
            if (!made) return nullptr;
            made->data = source->data;
            auto& d = made->data;
            d.flags = RE::EffectShaderData::Flags::kDisableParticleShader;
            d.addonModels = nullptr;
            d.ambientSound = nullptr;
            d.particleShaderFullParticleBirthRatio = d.particleShaderPersistantParticleCount = 0.0f;
            d.edgeEffectColor = d.fillTextureEffectColorKey1 = d.fillTextureEffectColorKey2 = d.fillTextureEffectColorKey3 = flash.color;
            d.edgeEffectAlphaFadeInTime = d.fillTextureEffectAlphaFadeInTime = 0.015f;
            d.edgeEffectFullAlphaTime = d.fillTextureEffectFullAlphaTime = 0.03f;
            d.edgeEffectAlphaFadeOutTime = d.fillTextureEffectAlphaFadeOutTime = flash.fadeSec;
            d.edgeEffectFullAlphaRatio = d.edgeEffectPersistentAlphaRatio = flash.edge;
            d.fillTextureEffectFullAlphaRatio = d.fillTextureEffectPersistentAlphaRatio = flash.fill;
            d.edgeEffectAlphaPulseAmplitude = d.fillTextureEffectAlphaPulseAmplitude = 0.0f;
            d.fillTextureEffectColorKeyScaleTimeColorKey1Scale = d.fillTextureEffectColorKeyScaleTimeColorKey2Scale =
                d.fillTextureEffectColorKeyScaleTimeColorKey3Scale = 1.0f;
            d.edgeEffectFallOff = 1.0f;
            d.colorScale = flash.scale;
            return made;
        }

        // 기본 게임의 셰이더를 고쳐 쓸 사본. 만들지 못하면 원본이고, 그때 두 번째 값이 거짓이다.
        std::pair<RE::TESEffectShader*, bool> Copy(RE::FormID vanilla)
        {
            auto* source = RE::TESForm::LookupByID<RE::TESEffectShader>(vanilla);
            auto* factory = RE::IFormFactory::GetConcreteFormFactoryByType<RE::TESEffectShader>();
            auto* made = source && factory ? factory->Create() : nullptr;
            if (!made) return { source, false };
            made->data = source->data;
            for (const auto texture : { &RE::TESEffectShader::fillTexture, &RE::TESEffectShader::particleShaderTexture, &RE::TESEffectShader::holesTexture,
                     &RE::TESEffectShader::membranePaletteTexture, &RE::TESEffectShader::particlePaletteTexture })
                (made->*texture).textureName = (source->*texture).textureName;
            return { made, true };
        }

        // 기본 게임의 얼음 셰이더는 몸 곳곳에 큰 얼음덩어리(IceFormDebris)를 붙인다. 몸이 덩어리에 끊겨 보이므로 살갗의 얼음만 남긴다.
        RE::TESEffectShader* MakeFrozen(RE::FormID vanilla)
        {
            const auto [made, own] = Copy(vanilla);
            if (own) made->data.addonModels = nullptr;
            return made;
        }

        // 기본 게임의 불 셰이더는 불덩이를 빠르게 쏘아 올려 머리와 어깨 위의 허공에 뜬다. 짧고 느리게 고쳐 몸에서 타게 한다.
        // 사라지는 1.5초 동안에도 불꽃이 나와, 맞기만 한 적이 점화된 것처럼 2초쯤 탔다. 빨리 꺼지게 해 점화와 가린다.
        RE::TESEffectShader* MakeFire(RE::FormID vanilla)
        {
            const auto [made, own] = Copy(vanilla);
            if (!own) return made;
            auto& d = made->data;
            d.particleShaderInitialVelocity3 = std::min(d.particleShaderInitialVelocity3, 26.0f);
            d.particleShaderAcceleration3 = std::min(d.particleShaderAcceleration3, 40.0f);
            d.particleShaderInitialSpeedAlongNormal = std::min(d.particleShaderInitialSpeedAlongNormal, 3.0f);
            d.particleShaderInitialSpeedAlongNormalVariance = std::min(d.particleShaderInitialSpeedAlongNormalVariance, 3.0f);
            d.particleShaderScaleKey1 = std::min(d.particleShaderScaleKey1, 8.0f);
            d.particleShaderScaleKey2 = std::min(d.particleShaderScaleKey2, 14.0f);
            d.edgeEffectAlphaFadeOutTime = std::min(d.edgeEffectAlphaFadeOutTime, 0.3f);
            d.fillTextureEffectAlphaFadeOutTime = std::min(d.fillTextureEffectAlphaFadeOutTime, 0.3f);
            d.particleShaderParticleBirthRampDownTime = std::min(d.particleShaderParticleBirthRampDownTime, 0.2f);
            return made;
        }

        RE::TESEffectShader* Shader(Look look)
        {
            // Skyrim.esm: FrostFXShader, FrostIceFormFXShader, ShockFXShaderNew, FireFXShader
            constexpr std::array<RE::FormID, 4> kVanilla{ 0x0001F03A, 0x000DC20D, 0x000D33A0, 0x0001B212 };
            static std::array<RE::TESEffectShader*, static_cast<std::size_t>(Look::Count)> shaders{};
            auto& shader = shaders[static_cast<std::size_t>(look)];
            if (shader) return shader;
            switch (look) {
            case Look::Frozen: return shader = MakeFrozen(kVanilla[static_cast<std::size_t>(look)]);
            case Look::Fire: return shader = MakeFire(kVanilla[static_cast<std::size_t>(look)]);
            case Look::BladeDash: return shader = Make({ { 255, 226, 178, 0 }, 0.10f, 1.6f, 0.45f, 2.2f });
            case Look::BladeEnd: return shader = Make({ { 255, 214, 150, 0 }, 0.45f, 1.2f, 0.10f, 1.6f });
            case Look::ShadeDash: return shader = Make({ { 61, 204, 118, 0 }, 0.16f, 1.4f, 0.30f, 1.6f });
            default: return shader = RE::TESForm::LookupByID<RE::TESEffectShader>(kVanilla[static_cast<std::size_t>(look)]);
            }
        }

        // 이미 입고 있으면 남은 시간만 늘린다. 수명이 다해 사라지는 중인 것은 되살릴 수 없으니 없는 것으로 본다.
        bool Extend(RE::ProcessLists& lists, RE::ObjectRefHandle who, const RE::TESEffectShader* shader, float seconds)
        {
            bool found = false;
            lists.ForEachShaderEffect([&](RE::ShaderReferenceEffect* effect) {
                if (effect->effectData != shader || effect->target != who || effect->finished || effect->age >= effect->lifetime)
                    return RE::BSContainer::ForEachResult::kContinue;
                effect->lifetime = std::max(effect->lifetime, effect->age + seconds);
                found = true;
                return RE::BSContainer::ForEachResult::kStop;
            });
            return found;
        }
    }

    void Wear(RE::TESObjectREFR* who, Look look, float seconds)
    {
        if (!who || look >= Look::Count || !(seconds > 0.0f) || !std::isfinite(seconds)) return;
        std::scoped_lock lock(g_mutex);
        auto& wanted = g_wanted[{ who->GetFormID(), look }];
        wanted = std::max(wanted, seconds);
    }

    void Hit(RE::TESObjectREFR* who, Core::DamageType type)
    {
        constexpr float kHitSec = 0.2f;  // 셰이더가 스스로 더 사라진다. 서리와 감전은 0.8~1.5초, 불은 0.3초
        switch (type) {
        case Core::DamageType::Cold: Wear(who, Look::Frost, kHitSec); break;
        case Core::DamageType::Lightning: Wear(who, Look::Shock, kHitSec); break;
        case Core::DamageType::Fire: Wear(who, Look::Fire, kHitSec); break;
        default: break;
        }
    }

    void Update()
    {
        std::map<Key, float> wanted;
        {
            std::scoped_lock lock(g_mutex);
            wanted.swap(g_wanted);
        }
        auto* lists = wanted.empty() ? nullptr : RE::ProcessLists::GetSingleton();
        if (!lists) return;
        for (const auto& [key, seconds] : wanted) {
            auto* who = RE::TESForm::LookupByID<RE::TESObjectREFR>(key.first);
            auto* shader = Shader(key.second);
            if (!who || !shader || who->IsDeleted() || who->IsDisabled() || !who->Is3DLoaded()) continue;
            // AE 1.6.1170의 ApplyEffectShader(ID 19872)는 마지막에 다른 함수로 건너뛰어 만든 효과를 돌려주지 않는다. 선언과 달리
            // 반환값이 1 같은 찌꺼기이므로 쓰지 않고, 입힌 것은 엔진의 목록에서 찾는다.
            if (!Extend(*lists, who->CreateRefHandle(), shader, seconds)) who->ApplyEffectShader(shader, seconds);
        }
    }

    void Reset()
    {
        std::scoped_lock lock(g_mutex);
        g_wanted.clear();
    }
}
