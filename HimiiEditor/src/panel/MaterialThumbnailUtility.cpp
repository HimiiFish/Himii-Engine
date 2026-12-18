#include "panel/MaterialThumbnailUtility.h"

#include "Module/Render/Mesh/MeshAsset.h"
#include "Module/Render/Mesh/MeshTangentUtility.h"
#include "Module/Render/RenderCore/Framebuffer.h"
#include "Module/Render/RHI/RenderCommand.h"
#include "Module/Render/Renderer/Renderer3D.h"
#include "Module/Render/RenderCore/Camera.h"
#include "Resource/AssetManager.h"

#include "Project/Project.h"
#include "World/Scene/PrefabSerializer.h"
#include "World/Scene/SceneSerializer.h"
#include "EngineCore/Core/Log.h"
#include <cmath>
#include <cstring>
#include <deque>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>

namespace Himii
{
    namespace
    {
        constexpr uint32_t MaterialThumbnailPixelSize = 128;
        constexpr float MaterialThumbnailBackgroundRed = 42.0f / 255.0f;
        constexpr float MaterialThumbnailBackgroundGreen = 42.0f / 255.0f;
        constexpr float MaterialThumbnailBackgroundBlue = 42.0f / 255.0f;

        std::unordered_map<uint64_t, Ref<Texture2D>> s_AssetThumbnailCache;
        std::deque<AssetHandle> s_PendingAssetThumbnailQueue;
        std::unordered_set<uint64_t> s_PendingAssetThumbnailKeys;

        Ref<Framebuffer> s_MaterialThumbnailFramebuffer;
        Ref<MeshAsset> s_MaterialThumbnailSphereMesh;

        Ref<MeshAsset> BuildUnitSphereMeshAsset()
        {
            Ref<MeshAsset> meshAsset = CreateRef<MeshAsset>();
            const int stackCount = 24;
            const int sectorCount = 48;
            const float radius = 0.5f;

            for (int stackIndex = 0; stackIndex <= stackCount; ++stackIndex)
            {
                const float stackAngle =
                        glm::pi<float>() / 2.0f
                        - static_cast<float>(stackIndex) * glm::pi<float>() / static_cast<float>(stackCount);
                const float ringRadius = radius * std::cos(stackAngle);
                const float positionY = radius * std::sin(stackAngle);

                for (int sectorIndex = 0; sectorIndex <= sectorCount; ++sectorIndex)
                {
                    const float sectorAngle =
                            static_cast<float>(sectorIndex) * 2.0f * glm::pi<float>()
                            / static_cast<float>(sectorCount);
                    MeshVertex vertex;
                    vertex.Position = {ringRadius * std::cos(sectorAngle), positionY,
                                       ringRadius * std::sin(sectorAngle)};
                    vertex.Normal = glm::normalize(vertex.Position);
                    vertex.TextureCoordinate = {static_cast<float>(sectorIndex) / static_cast<float>(sectorCount),
                                               static_cast<float>(stackIndex) / static_cast<float>(stackCount)};
                    meshAsset->Vertices.push_back(vertex);
                }
            }

            for (int stackIndex = 0; stackIndex < stackCount; ++stackIndex)
            {
                int firstRing = stackIndex * (sectorCount + 1);
                int secondRing = firstRing + sectorCount + 1;
                for (int sectorIndex = 0; sectorIndex < sectorCount; ++sectorIndex, ++firstRing, ++secondRing)
                {
                    if (stackIndex != 0)
                    {
                        meshAsset->Indices.push_back(static_cast<uint32_t>(firstRing));
                        meshAsset->Indices.push_back(static_cast<uint32_t>(firstRing + 1));
                        meshAsset->Indices.push_back(static_cast<uint32_t>(secondRing));
                    }
                    if (stackIndex != (stackCount - 1))
                    {
                        meshAsset->Indices.push_back(static_cast<uint32_t>(firstRing + 1));
                        meshAsset->Indices.push_back(static_cast<uint32_t>(secondRing + 1));
                        meshAsset->Indices.push_back(static_cast<uint32_t>(secondRing));
                    }
                }
            }

            MeshSubmesh submesh;
            submesh.IndexStart = 0;
            submesh.IndexCount = static_cast<uint32_t>(meshAsset->Indices.size());
            submesh.MaterialSlotIndex = 0;
            meshAsset->Submeshes.push_back(submesh);
            meshAsset->MaterialSlotNames.push_back("Material");
            GenerateMeshTangents(*meshAsset);
            return meshAsset;
        }

        void EnsureMaterialThumbnailResources()
        {
            if (!s_MaterialThumbnailFramebuffer)
            {
                FramebufferSpecification specification;
                specification.Width = MaterialThumbnailPixelSize;
                specification.Height = MaterialThumbnailPixelSize;
                specification.Attachments = {FramebufferFormat::RGBA8, FramebufferFormat::DEPTH24STENCIL8};
                s_MaterialThumbnailFramebuffer = Framebuffer::Create(specification);
            }

            if (!s_MaterialThumbnailSphereMesh)
                s_MaterialThumbnailSphereMesh = BuildUnitSphereMeshAsset();
        }

        SceneLightingParameters BuildStudioLighting()
        {
            SceneLightingParameters lighting;
            lighting.HasDirectionalLight = true;
            lighting.DirectionalLightDirection = glm::normalize(glm::vec3(-0.35f, -0.75f, -0.55f));
            lighting.DirectionalLightColor = glm::vec3(1.0f, 0.98f, 0.95f);
            lighting.DirectionalLightIntensity = 1.35f;
            lighting.AmbientColor = glm::vec3(1.0f, 1.0f, 1.0f);
            lighting.AmbientIntensity = 0.22f;
            lighting.HasShadowMap = false;
            lighting.PointLightCount = 1;
            lighting.PointLights[0].Position = glm::vec3(1.2f, 1.4f, 1.6f);
            lighting.PointLights[0].Color = glm::vec3(1.0f, 0.95f, 0.9f);
            lighting.PointLights[0].Intensity = 0.55f;
            lighting.PointLights[0].Range = 8.0f;
            return lighting;
        }

        void FlipRgbaRowsVertically(std::vector<uint8_t> &rgbaBytes, uint32_t width, uint32_t height)
        {
            const size_t rowByteCount = static_cast<size_t>(width) * 4u;
            std::vector<uint8_t> temporaryRow(rowByteCount);
            for (uint32_t rowIndex = 0; rowIndex < height / 2u; ++rowIndex)
            {
                uint8_t *topRow = rgbaBytes.data() + static_cast<size_t>(rowIndex) * rowByteCount;
                uint8_t *bottomRow =
                        rgbaBytes.data() + static_cast<size_t>(height - 1u - rowIndex) * rowByteCount;
                std::memcpy(temporaryRow.data(), topRow, rowByteCount);
                std::memcpy(topRow, bottomRow, rowByteCount);
                std::memcpy(bottomRow, temporaryRow.data(), rowByteCount);
            }
        }

        Ref<Texture2D> RenderAssetThumbnail(AssetManager *assetManager, AssetHandle assetHandle)
        {
            EnsureMaterialThumbnailResources();
            if (!s_MaterialThumbnailFramebuffer || !s_MaterialThumbnailSphereMesh || !assetManager)
                return nullptr;

            const auto& metadata = assetManager->GetAssetRegistry().at(assetHandle);
            Ref<Scene> previewScene;
            Ref<MeshAsset> mesh = s_MaterialThumbnailSphereMesh;
            glm::mat4 transform(1.0f);
            std::vector<AssetHandle> materials{assetHandle};
            if (metadata.Type == AssetType::Scene || metadata.Type == AssetType::Prefab)
            {
                // 预览只构造场景数据，不启动脚本、物理或音频。
                previewScene = CreateRef<Scene>();
                const auto path = Project::GetAssetFileSystemPath(metadata.FilePath);
                if (metadata.Type == AssetType::Scene)
                {
                    if (!SceneSerializer(previewScene).Deserialize(path.string()))
                        return nullptr;
                }
                else if (!PrefabSerializer::Instantiate(previewScene, path))
                    return nullptr;

                if (!previewScene->GetPrimaryCameraEntity())
                {
                    glm::vec3 lower(0), upper(0);
                    bool first = true;
                    for (auto identifier : previewScene->GetAllEntitiesWith<TransformComponent>())
                    {
                        const auto world = previewScene->GetEntityWorldTransformMatrix(Entity(identifier, previewScene.get()));
                        const glm::vec3 center(world[3]);
                        const glm::vec3 extent = (glm::abs(glm::vec3(world[0])) + glm::abs(glm::vec3(world[1]))
                                                   + glm::abs(glm::vec3(world[2]))) * 0.5f;
                        lower = first ? center - extent : glm::min(lower, center - extent);
                        upper = first ? center + extent : glm::max(upper, center + extent);
                        first = false;
                    }
                    Entity camera = previewScene->CreateEntity("Preview Camera");
                    const float span = std::max(1.0f, glm::length(upper - lower));
                    camera.GetComponent<TransformComponent>().Position = (lower + upper) * 0.5f + glm::vec3(0, 0, span);
                    auto& component = camera.AddComponent<CameraComponent>();
                    component.Primary = true;
                    component.Camera.SetOrthographic(span * 1.2f, 0.01f, span * 3.0f);
                }
            }
            else if (metadata.Type == AssetType::Mesh)
            {
                mesh = std::dynamic_pointer_cast<MeshAsset>(assetManager->GetAsset(assetHandle));
                if (!mesh || mesh->Vertices.empty())
                    return nullptr;
                glm::vec3 lower = mesh->Vertices.front().Position, upper = lower;
                for (const auto& vertex : mesh->Vertices)
                {
                    lower = glm::min(lower, vertex.Position);
                    upper = glm::max(upper, vertex.Position);
                }
                const float diameter = std::max(0.0001f, glm::length(upper - lower));
                transform = glm::rotate(transform, 0.32f, glm::vec3(1, 0, 0));
                transform = glm::rotate(transform, -0.55f, glm::vec3(0, 1, 0));
                transform = glm::scale(transform, glm::vec3(0.9f / diameter));
                transform = glm::translate(transform, -(lower + upper) * 0.5f);
                materials = mesh->DefaultMaterialHandles;
            }
            else if (metadata.Type != AssetType::Material || !assetManager->GetAsset(assetHandle))
                return nullptr;

            struct PreviewState
            {
                SceneLightingParameters Lighting = Renderer3D::GetSceneLighting();
                bool DisplayEncoding = Renderer3D::GetApplyDisplayEncoding();
                ~PreviewState()
                {
                    s_MaterialThumbnailFramebuffer->UnbindRestoringPrevious();
                    Renderer3D::SetApplyDisplayEncoding(DisplayEncoding);
                    Renderer3D::SetSceneLighting(Lighting);
                }
            } previousState;
            Renderer3D::SetSceneLighting(BuildStudioLighting());
            Renderer3D::SetApplyDisplayEncoding(true);

            s_MaterialThumbnailFramebuffer->BindCapturingPrevious();
            RenderCommand::SetClearColor({MaterialThumbnailBackgroundRed, MaterialThumbnailBackgroundGreen,
                                          MaterialThumbnailBackgroundBlue, 1.0f});
            RenderCommand::Clear();

            Camera previewCamera(glm::perspective(glm::radians(32.0f), 1.0f, 0.05f, 50.0f));
            const glm::vec3 cameraEye{0.0f, 0.12f, 1.75f};
            const glm::mat4 cameraWorldTransform = glm::inverse(
                    glm::lookAt(cameraEye, glm::vec3(0.0f, 0.0f, 0.0f), glm::vec3(0.0f, 1.0f, 0.0f)));

            if (previewScene)
                previewScene->RenderGameView(MaterialThumbnailPixelSize, MaterialThumbnailPixelSize);
            else
            {
                Renderer3D::BeginScene(previewCamera, cameraWorldTransform);
                Renderer3D::DrawMeshAsset(mesh, materials, transform);
                Renderer3D::EndScene();
            }

            std::vector<uint8_t> rgbaBytes;
            s_MaterialThumbnailFramebuffer->ReadColorPixels(0, rgbaBytes);

            if (rgbaBytes.size()
                != static_cast<size_t>(MaterialThumbnailPixelSize) * MaterialThumbnailPixelSize * 4u)
                return nullptr;

            FlipRgbaRowsVertically(rgbaBytes, MaterialThumbnailPixelSize, MaterialThumbnailPixelSize);

            Ref<Texture2D> thumbnailTexture =
                    Texture2D::Create(MaterialThumbnailPixelSize, MaterialThumbnailPixelSize);
            thumbnailTexture->SetData(rgbaBytes.data(), static_cast<uint32_t>(rgbaBytes.size()));
            return thumbnailTexture;
        }

        void EnqueueAssetThumbnail(AssetHandle assetHandle)
        {
            const uint64_t cacheKey = static_cast<uint64_t>(assetHandle);
            if (s_PendingAssetThumbnailKeys.find(cacheKey) != s_PendingAssetThumbnailKeys.end())
                return;
            if (s_AssetThumbnailCache.find(cacheKey) != s_AssetThumbnailCache.end())
                return;

            s_PendingAssetThumbnailKeys.insert(cacheKey);
            s_PendingAssetThumbnailQueue.push_back(assetHandle);
        }
    }

    Ref<Texture2D> GetOrCreateAssetThumbnail(AssetManager *assetManager, AssetHandle assetHandle)
    {
        if (assetHandle == 0 || !assetManager)
            return nullptr;

        const uint64_t cacheKey = static_cast<uint64_t>(assetHandle);
        const auto cacheIterator = s_AssetThumbnailCache.find(cacheKey);
        if (cacheIterator != s_AssetThumbnailCache.end())
            return cacheIterator->second;

        EnqueueAssetThumbnail(assetHandle);
        return nullptr;
    }

    void ProcessPendingAssetThumbnails(AssetManager *assetManager, uint32_t maxGenerationsPerFrame)
    {
        if (!assetManager || maxGenerationsPerFrame == 0)
            return;

        uint32_t generatedCount = 0;
        while (generatedCount < maxGenerationsPerFrame && !s_PendingAssetThumbnailQueue.empty())
        {
            const AssetHandle assetHandle = s_PendingAssetThumbnailQueue.front();
            s_PendingAssetThumbnailQueue.pop_front();
            const uint64_t cacheKey = static_cast<uint64_t>(assetHandle);
            s_PendingAssetThumbnailKeys.erase(cacheKey);

            if (s_AssetThumbnailCache.find(cacheKey) != s_AssetThumbnailCache.end())
                continue;

            if (!assetManager->IsAssetHandleValid(assetHandle))
                continue;

            Ref<Texture2D> thumbnailTexture;
            try
            {
                thumbnailTexture = RenderAssetThumbnail(assetManager, assetHandle);
            }
            catch (const std::exception& exception)
            {
                HIMII_CORE_WARNING("Thumbnail generation failed: {0}", exception.what());
            }
            s_AssetThumbnailCache.emplace(cacheKey, thumbnailTexture);

            ++generatedCount;
        }
    }

    void InvalidateMaterialThumbnail(AssetHandle assetHandle)
    {
        const uint64_t cacheKey = static_cast<uint64_t>(assetHandle);
        s_AssetThumbnailCache.erase(cacheKey);
        // 允许重新入队；若仍在队列中则保留，下一轮生成会覆盖缺失缓存。
    }

    void ClearAssetThumbnailCache()
    {
        s_AssetThumbnailCache.clear();
        s_PendingAssetThumbnailQueue.clear();
        s_PendingAssetThumbnailKeys.clear();
    }
}
