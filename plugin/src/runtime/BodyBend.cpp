#include "PCH.h"
#include "runtime/BodyBend.h"

#include "runtime/BodyTurn.h"
#include "runtime/CallHook.h"

#include <array>
#include <unordered_map>
#include <vector>

namespace SkyrimPoE::Runtime::BodyBend
{
    namespace
    {
        constexpr float kBendDeg = 38.0f;   // 허리에서 가슴까지 모두 더한 각도
        constexpr float kTwistDeg = 15.0f;  // 어깨가 돌아가는 각도
        constexpr float kHeadDeg = 30.0f;   // 머리가 뒤처지는 각도
        constexpr float kArmDeg = 38.0f;

        struct Bone
        {
            const char* name;
            float bend, twist, lag;  // 위의 각도에서 이 뼈가 맡는 몫
        };
        constexpr std::array kBones{
            Bone{ "NPC Spine [Spn0]", 0.28f, 0.0f, 0.0f },
            Bone{ "NPC Spine1 [Spn1]", 0.34f, 0.4f, 0.0f },
            Bone{ "NPC Spine2 [Spn2]", 0.38f, 0.6f, 0.0f },
            Bone{ "NPC Neck [Neck]", 0.0f, 0.0f, 0.4f * kHeadDeg },
            Bone{ "NPC Head [Head]", 0.0f, 0.0f, 0.6f * kHeadDeg },
            Bone{ "NPC L UpperArm [LUar]", 0.0f, 0.0f, kArmDeg },
            Bone{ "NPC R UpperArm [RUar]", 0.0f, 0.0f, kArmDeg },
        };

        struct Entry
        {
            RE::ActorHandle who;
            Pose pose;
        };
        std::unordered_map<std::uint32_t, Entry> g_bodies;

        // 돌리기 전의 자리. 그리고 나면 되돌린다. 동작이 멈춘 몸은 엔진이 뼈를 다시 쓰지 않아, 두면 꺾인 채로 굳는다.
        struct Kept
        {
            RE::NiPointer<RE::NiAVObject> node;
            RE::NiTransform world;
        };
        std::vector<Kept> g_kept;
        std::uint32_t g_drawn = 0;

        using Draw = void (*)(RE::Main*);
        std::atomic<Draw> g_draw{ nullptr };
        bool g_installed = false;
        std::vector<void (*)()> g_works;

        RE::NiAVObject* Find(RE::NiAVObject* root, std::size_t bone)
        {
            static const auto names = [] {
                std::array<RE::BSFixedString, kBones.size()> all;
                for (std::size_t i = 0; i < all.size(); ++i) all[i] = kBones[i].name;
                return all;
            }();
            return root ? root->GetObjectByName(names[bone]) : nullptr;
        }

        void Keep(RE::NiAVObject& node)
        {
            g_kept.push_back({ RE::NiPointer{ &node }, node.world });
            auto* parent = node.AsNode();
            if (!parent) return;
            for (const auto& child : parent->GetChildren()) {
                if (child) Keep(*child);
            }
        }

        // pivot을 축으로 node와 그 아래를 모두 돌린다.
        void Rotate(RE::NiAVObject& node, const RE::NiPoint3& pivot, const RE::NiMatrix3& turn)
        {
            node.world.rotate = turn * node.world.rotate;
            node.world.translate = pivot + turn * (node.world.translate - pivot);
            auto* parent = node.AsNode();
            if (!parent) return;
            for (const auto& child : parent->GetChildren()) {
                if (child) Rotate(*child, pivot, turn);
            }
        }

        void Bend(const Entry& body)
        {
            const auto who = body.who.get();
            const RE::NiPointer<RE::NiAVObject> root{ who && who->Is3DLoaded() ? who->Get3D(false) : nullptr };
            auto* waist = Find(root.get(), 0);
            if (!waist) return;
            Keep(*waist);
            const auto& pose = body.pose;
            for (std::size_t i = 0; i < kBones.size(); ++i) {
                const auto& share = kBones[i];
                auto* bone = i == 0 ? waist : Find(root.get(), i);
                if (!bone) continue;
                const auto turn = Tilt(pose.x, pose.y, kBendDeg * share.bend) * Tilt(pose.lagX, pose.lagY, share.lag) * Turn(pose.twist * kTwistDeg * share.twist);
                Rotate(*bone, bone->world.translate, turn);
            }
            ++g_drawn;
        }

        void Thunk(RE::Main* main)
        {
            for (const auto& [id, body] : g_bodies) Bend(body);
            for (const auto work : g_works) work();
            if (const auto draw = g_draw.load(std::memory_order_acquire)) draw(main);
            for (const auto& kept : g_kept) kept.node->world = kept.world;
            g_kept.clear();
        }
    }

    bool Install()
    {
        g_installed = CallHook::Install(Addresses::kAeDrawSite, Addresses::kAeDrawId, g_draw, Draw{ &Thunk });
        SKSE::log::info("BodyBend: draw hook {}.", g_installed);
        return g_installed;
    }

    bool Fits(const RE::Actor& actor)
    {
        if (!g_installed) return false;
        auto* root = actor.Get3D(false);
        return Find(root, 0) && Find(root, 1) && Find(root, 2);
    }

    void Set(const RE::ActorHandle& who, const Pose& pose)
    {
        auto& body = g_bodies[who.native_handle()];
        body.who = who;
        body.pose = pose;
    }

    void Drop(const RE::ActorHandle& who) { g_bodies.erase(who.native_handle()); }
    void Clear() { g_bodies.clear(); }
    void OnDraw(void (*work)()) { g_works.push_back(work); }
    std::uint32_t DrawnForTest() { return g_drawn; }
}
