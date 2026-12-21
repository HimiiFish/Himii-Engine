#pragma once

#include "EngineCore/Core/Core.h"
#include <cstdint>

namespace Himii
{
    class Framebuffer;

    /// 全屏 HDR → LDR。未光照 2D 走显示空间直出；3D / 将来的 2D 光照走电影曲线。
    enum class SceneColorResolveEncoding
    {
        DisplayReferred = 0,
        SceneReferredFilmic = 1
    };

    class SceneColorResolvePass
    {
    public:
        static void Init();
        static void Shutdown();

        /// 2D 工程或正交相机：显示空间直出。透视 3D：ACES + sRGB。
        static SceneColorResolveEncoding SelectEncoding(bool projectIsTwoDimensional,
                                                        bool cameraIsOrthographic);

        /// 将 HDR 颜色写入当前显示目标。可选遮罩的整数附件 1 仅包含所选实体，主选择使用较亮的描边。
        static void Resolve(const Ref<Framebuffer> &sourceFramebuffer, float exposure,
                            SceneColorResolveEncoding encoding =
                                    SceneColorResolveEncoding::SceneReferredFilmic,
                            const Ref<Framebuffer> &selectionMask = {}, uint32_t activeIdentifier = 0);

        /// 无主相机时使用的默认曝光。
        static constexpr float DefaultExposure = 1.0f;
        static float ClampExposure(float exposure);
    };
}
