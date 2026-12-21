#pragma once

#include <cstdint>
#include <vector>
#include <glm/mat4x4.hpp>

namespace Himii
{
    class Scene;
    class EditorCamera;
    class SceneCamera;
    class Entity;

    /// 场景世界内容绘制（精灵 / Tilemap / 网格 / 粒子等）。
    class SceneRenderer
    {
    public:
        /// 用 Primary Camera 绘制 Game 世界；无有效相机或尺寸为 0 时返回 false。
        static bool RenderGameWorld(Scene &scene, uint32_t targetWidth, uint32_t targetHeight);

        /// 按指定相机的投影和世界变换绘制场景，不调整场景尺寸或切换主相机。
        static bool RenderGameWorld(Scene &scene, const SceneCamera &camera, const glm::mat4 &cameraTransform);

        /// 用编辑相机绘制世界（Editor / Simulate 共用）。
        static void RenderWorld(Scene &scene, EditorCamera &camera);

        /// 只将所选实体绘入当前独立目标的整数附件 1，调用方须将该附件清为 -1 并清空深度。
        static void RenderSelectionMask(Scene &scene, EditorCamera &camera, const std::vector<Entity> &selection);
    };
}
