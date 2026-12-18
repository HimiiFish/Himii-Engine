#pragma once

#include "Engine.h"
#include <string>

namespace Himii
{
    class EntitySnapshot
    {
    public:
        static std::string Serialize(Entity entity);
        static std::string SerializeSubtree(const Ref<Scene>& scene, Entity rootEntity);
        static Entity Restore(const Ref<Scene>& scene, const std::string& yaml);
        static void RestoreSubtree(const Ref<Scene>& scene, const std::string& yaml);
        /// 一起复制互不嵌套的子树，重定向组内引用，保留外部父级和引用。
        static std::vector<Entity> DuplicateSubtrees(const Ref<Scene> &scene, const std::vector<Entity> &roots);
    };
}
