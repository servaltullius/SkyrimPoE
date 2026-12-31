#pragma once

// 보이는 몸 전체를 옮기고 돌리는 노드. 동작 클립은 그 아래의 뼈만 쓰므로 여기서 준 값이 남는다.
// 뼈대마다 이름이 달라서(사람은 NPC, 트롤은 _) 동작의 첫 뼈를 담은 노드를 찾는다. 그 뼈가 3D의 뿌리에 바로 달린
// 뼈대(얼음 망령, 드워븐 구체)에는 없다. 뿌리는 엔진이 액터의 자리로 쓰므로 건드리지 않는다. 주 갱신에서만 쓴다.
namespace SkyrimPoE::Runtime
{
    class BodyNode
    {
    public:
        // offset과 turn은 세계 좌표다. 노드가 없으면 거짓이다.
        bool Set(const RE::Actor& actor, const RE::NiPoint3& offset, const RE::NiMatrix3& turn)
        {
            auto* node = Find(actor);
            if (!node) return false;
            if (node != node_) {
                node_ = node;
                base_ = node->local.translate;
                turn_ = node->local.rotate;
            }
            const auto* parent = node->parent;
            const float scale = parent && parent->world.scale > 0.0f ? parent->world.scale : 1.0f;
            node->local.translate = base_ + (parent ? parent->world.rotate.Transpose() * offset : offset) / scale;
            node->local.rotate = (parent ? parent->world.rotate.Transpose() * turn * parent->world.rotate : turn) * turn_;
            return true;
        }

        // 옮기거나 돌리지 않은 몸의 무게중심이 액터의 자리에서 벗어난 만큼(세계 좌표의 수평). 앞 장의 자세에서 읽는다.
        [[nodiscard]] RE::NiPoint3 Lean(const RE::Actor& actor) const
        {
            static const RE::BSFixedString kCenter{ "NPC COM [COM ]" };
            const auto* node = Find(actor);
            const auto* center = node && node->parent ? actor.Get3D(false)->GetObjectByName(kCenter) : nullptr;
            const auto* root = center ? center->parent : nullptr;
            if (!root || root->parent != node) return {};
            const auto at = root->local.translate + root->local.rotate * center->local.translate * root->local.scale;
            auto lean = node->parent->world.rotate * ((node == node_ ? turn_ : node->local.rotate) * at) * node->world.scale;
            lean.z = 0.0f;
            return std::isfinite(lean.x) && std::isfinite(lean.y) ? lean : RE::NiPoint3{};
        }

        // 3D가 새로 만들어졌으면 되돌릴 것이 없다.
        void Restore(const RE::Actor* actor)
        {
            if (node_ && actor && Find(*actor) == node_) {
                node_->local.translate = base_;
                node_->local.rotate = turn_;
            }
            node_ = nullptr;
        }

        [[nodiscard]] bool Moved() const { return node_ != nullptr; }

    private:
        static RE::NiAVObject* Find(const RE::Actor& actor)
        {
            static const RE::BSFixedString kFirstBone{ "NPC Root [Root]" };
            auto* root = actor.Get3D(false);
            const auto* bone = root ? root->GetObjectByName(kFirstBone) : nullptr;
            return bone && bone->parent != root ? bone->parent : nullptr;
        }

        RE::NiAVObject* node_ = nullptr;  // 견주는 데만 쓴다. 쓰기 전에 늘 다시 찾는다
        RE::NiPoint3 base_;
        RE::NiMatrix3 turn_;
    };
}
