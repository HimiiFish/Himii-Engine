#pragma once

#include "Module/Render/RenderCore/Texture.h"
#include "EngineCore/Core/Core.h"
#include "Resource/Asset.h"

namespace Himii
{
    class AssetManager;

    /// 材质、模型、场景和预制体共用离屏渲染队列，尚未生成时返回空。
    Ref<Texture2D> GetOrCreateAssetThumbnail(AssetManager *assetManager, AssetHandle assetHandle);

    /// 每帧处理排队中的缩略图生成（默认每帧最多 2 张）。
    void ProcessPendingAssetThumbnails(AssetManager *assetManager, uint32_t maxGenerationsPerFrame = 2);

    void InvalidateMaterialThumbnail(AssetHandle assetHandle);
    void ClearAssetThumbnailCache();
}
