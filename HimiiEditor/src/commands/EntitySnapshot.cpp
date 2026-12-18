#include "EntitySnapshot.h"
#include "World/Scene/SceneSerializer.h"
#include "Module/Script/ScriptEngine.h"
#include <unordered_map>
#include <functional>
#include <yaml-cpp/yaml.h>

namespace Himii
{
    std::string EntitySnapshot::Serialize(Entity entity)
    {
        YAML::Emitter output;
        SceneSerializer::SerializeEntity(output, entity);
        return std::string(output.c_str());
    }

    std::string EntitySnapshot::SerializeSubtree(const Ref<Scene>& scene, Entity rootEntity)
    {
        YAML::Emitter output;
        output << YAML::BeginSeq;

        std::function<void(Entity)> serializeRecursive = [&](Entity entity)
        {
            if (!entity)
                return;

            SceneSerializer::SerializeEntity(output, entity);
            for (UUID childIdentifier : scene->GetEntityChildren(entity))
                serializeRecursive(scene->GetEntityByUUID(childIdentifier));
        };

        serializeRecursive(rootEntity);
        output << YAML::EndSeq;
        return std::string(output.c_str());
    }

    std::vector<Entity> EntitySnapshot::DuplicateSubtrees(const Ref<Scene> &scene, const std::vector<Entity> &roots)
    {
        std::vector<YAML::Node> nodes;
        std::unordered_map<uint64_t, uint64_t> replacements;
        std::vector<Entity> result;
        try
        {
            for (Entity root : roots)
            {
                if (!root || root.HasComponent<CanvasComponent>())
                    return {};
                const auto subtree = YAML::Load(SerializeSubtree(scene, root));
                for (YAML::Node node : subtree)
                {
                    const auto original = node["Entity"].as<uint64_t>();
                    if (!replacements.emplace(original, static_cast<uint64_t>(UUID())).second)
                        return {};
                    nodes.push_back(node);
                }
            }
            auto remap = [&](YAML::Node value)
            {
                if (value && value.IsScalar())
                {
                    const auto found = replacements.find(value.as<uint64_t>());
                    if (found != replacements.end())
                        value = found->second;
                }
            };
            for (auto &node : nodes)
            {
                remap(node["Entity"]);
                if (node["RelationshipComponent"])
                    remap(node["RelationshipComponent"]["Parent"]);
                if (node["CameraComponent"])
                    node["CameraComponent"]["Primary"] = false;
                if (node["ScriptComponent"] && node["ScriptComponent"]["ScriptFields"])
                {
                    for (YAML::Node field : node["ScriptComponent"]["ScriptFields"])
                    {
                        const auto type = static_cast<ScriptFieldType>(field["Type"].as<int>());
                        if (type == ScriptFieldType::Entity || type == ScriptFieldType::Button)
                            remap(field["Data"]);
                    }
                }
                SceneSerializer::DeserializeEntity(node, scene);
            }
            scene->RebuildHierarchyCache();
            for (Entity root : roots)
            {
                auto copy = scene->GetEntityByUUID(replacements.at(root.GetUUID()));
                if (copy && copy.HasComponent<TagComponent>())
                    copy.GetComponent<TagComponent>().Tag += " (Copy)";
                result.push_back(copy);
            }
        }
        catch (const std::exception &error)
        {
            for (const auto &[source, identifier] : replacements)
                if (auto entity = scene->GetEntityByUUID(identifier))
                    scene->DestroyEntity(entity);
            HIMII_CORE_ERROR("Could not duplicate selection: {0}", error.what());
            return {};
        }
        return result;
    }

    Entity EntitySnapshot::Restore(const Ref<Scene>& scene, const std::string& yaml)
    {
        YAML::Node node = YAML::Load(yaml);
        if (!node["Entity"])
            return {};

        UUID entityIdentifier = node["Entity"].as<uint64_t>();
        Entity existingEntity = scene->GetEntityByUUID(entityIdentifier);
        if (existingEntity)
            scene->DestroyEntity(existingEntity);

        SceneSerializer::DeserializeEntity(node, scene);
        scene->RebuildHierarchyCache();
        return scene->GetEntityByUUID(entityIdentifier);
    }

    void EntitySnapshot::RestoreSubtree(const Ref<Scene>& scene, const std::string& yaml)
    {
        YAML::Node nodes = YAML::Load(yaml);
        if (!nodes.IsSequence())
            return;

        for (YAML::const_iterator iterator = nodes.begin(); iterator != nodes.end(); ++iterator)
        {
            YAML::Node node = *iterator;
            SceneSerializer::DeserializeEntity(node, scene);
        }

        scene->RebuildHierarchyCache();
    }
}
