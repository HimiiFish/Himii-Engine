#include "Hepch.h"
#include "EngineCore/Core/FileSystem.h"
#include "UserInterfaceAsset.h"
#include "Resource/ResourceSystem.h"
#include "Resource/AssetManager.h"
#include "World/Scene/Entity.h"
#include "World/Scene/SceneSerializer.h"
#include <fstream>
#include <unordered_map>
#include <unordered_set>
#include <yaml-cpp/yaml.h>

namespace Himii
{
    namespace
    {
        // 在反序列化组件之前检查整棵树，避免层级修复逻辑把断开的节点提升为根。
        uint64_t ValidateTree(const YAML::Node& nodes, UserInterfaceKind kind)
        {
            if (!nodes.IsSequence())
                return 0;
            uint64_t root = 0;
            std::unordered_map<uint64_t, std::vector<uint64_t>> children;
            std::unordered_set<uint64_t> identifiers;
            for (const auto& node : nodes)
            {
                if (!node.IsMap() || !node["RectTransformComponent"] || node["TransformComponent"])
                    return 0;
                const auto identifier = node["Entity"].as<uint64_t>();
                if (!identifier || !identifiers.insert(identifier).second)
                    return 0;
                const auto relationship = node["RelationshipComponent"];
                const auto parent = relationship ? relationship["Parent"].as<uint64_t>() : 0;
                if (node["CanvasComponent"].IsDefined() != (!parent && kind == UserInterfaceKind::Screen))
                    return 0;
                if (parent)
                    children[parent].push_back(identifier);
                else if (root)
                    return 0;
                else
                    root = identifier;
            }
            if (!root)
                return 0;
            std::vector<uint64_t> pending{root};
            while (!pending.empty())
            {
                const auto current = pending.back();
                pending.pop_back();
                identifiers.erase(current);
                const auto found = children.find(current);
                if (found != children.end())
                    pending.insert(pending.end(), found->second.begin(), found->second.end());
            }
            return identifiers.empty() ? root : 0;
        }
    }

    bool UserInterfaceAsset::CanEmbed(AssetHandle document, AssetHandle widget)
    {
        auto manager = ResourceSystem::GetAssetManager();
        if (!manager || !static_cast<uint64_t>(document))
            return false;
        std::unordered_set<UUID> stack{document};
        std::unordered_set<UUID> complete;
        const auto check = [&](auto&& visit, UUID handle) -> bool
        {
            if (complete.count(handle))
                return true;
            if (stack.size() >= 64 || !stack.insert(handle).second)
                return false;
            auto asset = std::dynamic_pointer_cast<UserInterfaceAsset>(manager->GetAsset(handle));
            if (!asset || asset->GetKind() != UserInterfaceKind::Widget)
                return false;
            for (auto entity : asset->m_Scene->GetAllEntitiesWith<UserInterfaceWidgetComponent>())
            {
                const auto child = asset->m_Scene->Registry().get<UserInterfaceWidgetComponent>(entity).Widget;
                if (static_cast<uint64_t>(child) && !visit(visit, child))
                    return false;
            }
            stack.erase(handle);
            complete.insert(handle);
            return true;
        };
        return check(check, widget);
    }

    Ref<UserInterfaceAsset> UserInterfaceAsset::Create(UserInterfaceKind kind, const std::string& name)
    {
        auto asset = CreateRef<UserInterfaceAsset>();
        asset->m_Kind = kind;
        asset->m_Scene = CreateRef<Scene>();
        Entity root = kind == UserInterfaceKind::Screen ? asset->m_Scene->CreateCanvasEntity(name)
                                                        : asset->m_Scene->CreateUIEntity(name);
        asset->m_Root = root.GetUUID();
        asset->m_Scene->RebuildHierarchyCache();
        return asset;
    }

    Ref<UserInterfaceAsset> UserInterfaceAsset::Load(const std::filesystem::path& path)
    {
        try
        {
            auto stream = FileSystem::OpenProjectFile(path);
            if (!stream)
                throw std::runtime_error("Cannot read file");
            const auto document = YAML::Load(*stream);
            const auto kind = document["Kind"].as<std::string>();
            if (document["AssetType"].as<std::string>() != Asset::AssetTypeToString(AssetType::UserInterface)
                || (kind != "Screen" && kind != "Widget"))
                throw std::runtime_error("Invalid UI asset type");
            auto asset = CreateRef<UserInterfaceAsset>();
            asset->m_Kind = kind == "Screen" ? UserInterfaceKind::Screen : UserInterfaceKind::Widget;
            const auto nodes = document["Entities"];
            asset->m_Root = ValidateTree(nodes, asset->m_Kind);
            if (!static_cast<uint64_t>(asset->m_Root))
                throw std::runtime_error("Invalid UI hierarchy");
            asset->m_Scene = CreateRef<Scene>();
            for (YAML::Node node : nodes)
                SceneSerializer::DeserializeEntity(node, asset->m_Scene);
            asset->m_Scene->RebuildHierarchyCache();
            return asset;
        }
        catch (const std::exception& exception)
        {
            HIMII_CORE_ERROR("Cannot load UI asset {0}: {1}", path.u8string(), exception.what());
            return {};
        }
    }

    bool UserInterfaceAsset::Save(const std::filesystem::path& path) const
    {
        if (!m_Scene)
            return false;
        try
        {
            YAML::Emitter output;
            output << YAML::BeginMap << YAML::Key << "AssetType" << YAML::Value << Asset::AssetTypeToString(GetType())
                   << YAML::Key << "Kind" << YAML::Value << (m_Kind == UserInterfaceKind::Screen ? "Screen" : "Widget")
                   << YAML::Key << "Entities" << YAML::Value << YAML::BeginSeq;
            for (auto handle : m_Scene->GetAllEntitiesWith<IDComponent>())
                SceneSerializer::SerializeEntity(output, Entity(handle, m_Scene.get()));
            output << YAML::EndSeq << YAML::EndMap;
            if (!output.good() || ValidateTree(YAML::Load(output.c_str())["Entities"], m_Kind) != static_cast<uint64_t>(m_Root))
                throw std::runtime_error("Invalid UI hierarchy");
            std::ofstream stream(path, std::ios::binary | std::ios::trunc);
            stream << output.c_str();
            stream.close();
            if (!stream)
                throw std::runtime_error("Cannot write file");
            ++s_Revision;
            return true;
        }
        catch (const std::exception& exception)
        {
            HIMII_CORE_ERROR("Cannot save UI asset {0}: {1}", path.u8string(), exception.what());
            return false;
        }
    }
}
