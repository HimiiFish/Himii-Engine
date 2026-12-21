#include "SceneHierarchyPanel.h"
#include "EditorLayoutDefaults.h"
#include "Module/UserInterface/UserInterfaceAsset.h"
#include "ScriptSource.h"
#include "commands/EditorCommandHistory.h"
#include "commands/EditorCommands.h"
#include "Project/Project.h"
#include "Resource/ResourceSystem.h"

#include "World/Scene/PrefabSerializer.h"
#include "EngineCore/Utils/PlatformUtils.h"
#include "Resource/AssetManager.h"
#include "Module/Render/Renderer/Font.h"
#include "EngineCore/Core/Log.h"

#include "panel/ComponentInspector/ComponentInspectorDrawContext.h"
#include "panel/ComponentInspector/ComponentInspectorRegistry.h"
#include "InspectorControls.h"

#include <imgui.h>
#include <algorithm>
#include <cctype>
#include <filesystem>
#include <cstdio>

namespace Himii
{
    namespace
    {
        void DrawEntityIcon(ImVec2 center)
        {
            ImDrawList* drawing = ImGui::GetWindowDrawList();
            const float unit = ImGui::GetFontSize() / 18.0f;
            const float stroke = 1.4f * unit;
            auto point = [&](float x, float y)
            {
                return ImVec2(center.x + x * unit, center.y + y * unit);
            };
            const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text, 0.75f);
            const ImVec2 cube[] = {point(0, -8), point(7, -4), point(7, 4), point(0, 8),
                                   point(-7, 4), point(-7, -4)};
            drawing->AddPolyline(cube, IM_ARRAYSIZE(cube), color, ImDrawFlags_Closed, stroke);
            drawing->AddLine(cube[5], center, color, stroke);
            drawing->AddLine(cube[1], center, color, stroke);
            drawing->AddLine(center, cube[3], color, stroke);
        }

        bool ContainsCaseInsensitive(const std::string &text, const std::string &searchFilter)
        {
            if (searchFilter.empty())
                return true;

            auto toLowercaseCharacter = [](unsigned char character)
            {
                return static_cast<char>(std::tolower(character));
            };

            std::string lowercaseText(text.size(), '\0');
            std::transform(text.begin(), text.end(), lowercaseText.begin(), toLowercaseCharacter);

            std::string lowercaseFilter(searchFilter.size(), '\0');
            std::transform(searchFilter.begin(), searchFilter.end(), lowercaseFilter.begin(),
                           toLowercaseCharacter);
            return lowercaseText.find(lowercaseFilter) != std::string::npos;
        }
    }

    SceneHierarchyPanel::SceneHierarchyPanel()
    {
        m_ComponentIcons["Transform"] = Texture2D::Create("resources/icons/Component_Transform.png");
        m_ComponentIcons["Camera"] = Texture2D::Create("resources/icons/Component_Camera.png");
        m_ComponentIcons["Light"] = Texture2D::Create("resources/icons/Component_Light.png");
        m_ComponentIcons["Script"] = Texture2D::Create("resources/icons/Component_Script.png");
        m_ComponentIcons["Sprite Renderer"] = Texture2D::Create("resources/icons/Component_SpriteRenderer.png");
        m_ComponentIcons["Circle Renderer"] = Texture2D::Create("resources/icons/Component_CircleRenderer.png");
        m_ComponentIcons["Rigidbody2D"] = Texture2D::Create("resources/icons/Component_Rigidbody.png");
        m_ComponentIcons["Box Collider2D"] = Texture2D::Create("resources/icons/Component_BoxCollider.png");
        m_ComponentIcons["Circle Collider2D"] = Texture2D::Create("resources/icons/Component_CircleCollider.png");
        m_ComponentIcons["Sprite Animation"] = Texture2D::Create("resources/icons/Component_Animator.png");
        m_ComponentIcons["Mesh Renderer"] = Texture2D::Create("resources/icons/Component_SpriteRenderer.png");
    }

    SceneHierarchyPanel::SceneHierarchyPanel(const Ref<Scene>& context)
        : SceneHierarchyPanel()
    {
        SetContext(context);
    }

    void SceneHierarchyPanel::SetContext(const Ref<Scene> &context)
    {
        if (m_Context != context)
        {
            m_PendingInspectorChange.reset();
            m_ComponentClipboard.reset();
            m_CreateScript = {};
            m_RevealRequest.clear();
            m_PropertySearch.fill(0);
            m_InspectorTargets.clear();
            m_LockedEntityIdentifier = 0;
            SetSelectedEntity({});
        }
        m_RenameTarget = 0;
        m_FocusRename = false;
        m_EntitySearch.fill(0);
        m_Context = context;
        if (m_Context)
            m_Context->RebuildHierarchyCache();
    }

    void SceneHierarchyPanel::SetCommandHistory(EditorCommandHistory* commandHistory)
    {
        m_CommandHistory = commandHistory;
    }

    void SceneHierarchyPanel::SetPrefabAuthoringEnabled(bool enabled)
    {
        m_PrefabAuthoringEnabled = enabled;
    }

    Entity SceneHierarchyPanel::GetSelectedEntity()
    {
        if (m_SelectionContext && (!m_Context || !m_Context->Registry().valid(static_cast<entt::entity>(m_SelectionContext))))
            SetSelectedEntities(m_Selection, false);
        return m_SelectionContext;
    }

    void SceneHierarchyPanel::SetSelectedEntity(Entity entity)
    {
        SetSelectedEntities({entity});
    }

    void SceneHierarchyPanel::SetSelectedEntities(const std::vector<Entity> &entities, bool reveal)
    {
        std::vector<Entity> selection;
        std::unordered_set<uint32_t> seen;
        for (Entity entity : entities)
        {
            const auto handle = static_cast<entt::entity>(entity);
            if (entity && m_Context && entity == Entity(handle, m_Context.get())
                && m_Context->Registry().valid(handle) && seen.insert(static_cast<uint32_t>(entity)).second)
                selection.push_back(entity);
        }
        m_Selection = std::move(selection);
        m_SelectedHandles = std::move(seen);
        m_SelectionContext = m_Selection.empty() ? Entity{} : m_Selection.back();
        m_RangeAnchor = m_SelectionContext;
        m_RevealSelection = reveal && m_SelectionContext;
    }

    std::vector<Entity> SceneHierarchyPanel::GetSelectedEntities(bool rootsOnly)
    {
        std::vector<Entity> result;
        for (Entity entity : m_Selection)
        {
            if (!m_Context || !m_Context->Registry().valid(static_cast<entt::entity>(entity)))
                continue;
            if (rootsOnly)
            {
                Entity parent = m_Context->GetParentEntity(entity);
                while (parent && !m_SelectedHandles.count(static_cast<uint32_t>(parent)))
                    parent = m_Context->GetParentEntity(parent);
                if (parent)
                    continue;
            }
            result.push_back(entity);
        }
        return result;
    }

    void SceneHierarchyPanel::RestoreSelection(const std::vector<UUID> &identifiers)
    {
        std::vector<Entity> entities;
        for (UUID identifier : identifiers)
            entities.push_back(m_Context->GetEntityByUUID(identifier));
        SetSelectedEntities(entities);
    }

    void SceneHierarchyPanel::SelectHierarchyRow(Entity entity)
    {
        const bool append = ImGui::GetIO().KeyCtrl;
        auto selection = append ? GetSelectedEntities() : std::vector<Entity>{};
        const auto anchor = m_RangeAnchor;
        auto first = std::find(m_VisibleRows.begin(), m_VisibleRows.end(), anchor);
        auto last = std::find(m_VisibleRows.begin(), m_VisibleRows.end(), entity);
        if (ImGui::GetIO().KeyShift && first != m_VisibleRows.end() && last != m_VisibleRows.end())
        {
            if (first > last)
                std::swap(first, last);
            selection.insert(selection.end(), first, last + 1);
            selection.erase(std::remove(selection.begin(), selection.end(), entity), selection.end());
            selection.push_back(entity);
            SetSelectedEntities(selection, false);
            m_RangeAnchor = anchor;
            return;
        }
        auto found = std::find(selection.begin(), selection.end(), entity);
        if (found == selection.end())
            selection.push_back(entity);
        else
            selection.erase(found);
        SetSelectedEntities(selection, false);
    }

    void SceneHierarchyPanel::DeleteSelection()
    {
        auto roots = GetSelectedEntities(true);
        if (!m_Context || roots.empty() || std::any_of(roots.begin(), roots.end(),
            [this](Entity entity) { return entity.GetUUID() == m_UserInterfaceRoot; }))
            return;
        std::vector<UUID> previous;
        for (Entity entity : GetSelectedEntities())
            previous.push_back(entity.GetUUID());
        auto group = CreateScope<EditorCommandGroup>();
        for (Entity root : roots)
            group->Add(CreateScope<DeleteEntityCommand>(m_Context, root));
        group->SetSelectionCallback([this, previous](bool deleted)
        {
            if (deleted)
                SetSelectedEntity({});
            else
                RestoreSelection(previous);
        });
        group->Description = "Delete Selection";
        if (m_CommandHistory)
            m_CommandHistory->Execute(std::move(group));
        else
            group->Execute();
    }

    void SceneHierarchyPanel::DrawHierarchyRoots(bool userInterfaceEntities)
    {
        if (!m_Context)
            return;

        for (Entity rootEntity : m_Context->GetRootEntities(userInterfaceEntities))
            DrawEntityNode(rootEntity);
    }

    void SceneHierarchyPanel::HandleEntityReparent(Entity draggedEntity, Entity newParentEntity)
    {
        if (!m_Context || !draggedEntity)
            return;
        if (static_cast<uint64_t>(m_UserInterfaceRoot) && (!newParentEntity || draggedEntity.GetUUID() == m_UserInterfaceRoot))
            return;
        if (draggedEntity == newParentEntity || m_Context->GetParentEntity(draggedEntity) == newParentEntity
            || (newParentEntity && m_Context->IsEntityDescendantOf(newParentEntity, draggedEntity)))
            return;

        if (newParentEntity && !m_Context->EntitiesShareTransformDomain(draggedEntity, newParentEntity))
            return;

        if (m_CommandHistory)
        {
            m_CommandHistory->Execute(
                    CreateScope<ReparentEntityCommand>(m_Context, draggedEntity, newParentEntity, true));
        }
        else
        {
            m_Context->SetEntityParent(draggedEntity, newParentEntity, true);
        }
    }

    void SceneHierarchyPanel::BeginRename(Entity entity)
    {
        SetSelectedEntity(entity);
        m_RenameTarget = entity.GetUUID();
        const auto& name = entity.GetComponent<TagComponent>().Tag;
        m_RenameBuffer.assign(name.begin(), name.end());
        m_RenameBuffer.resize(name.size() + 256, '\0');
        m_FocusRename = true;
    }

    void SceneHierarchyPanel::SetUserInterfaceRoot(UUID root, AssetHandle handle)
    {
        m_UserInterfaceRoot = root;
        m_UserInterfaceAsset = handle;
        m_EntityPayload = "HUI_" + std::to_string(static_cast<uint64_t>(handle));
        SetPrefabAuthoringEnabled(false);
        SetSelectedEntity(m_Context->GetEntityByUUID(root));
    }

    void SceneHierarchyPanel::AcceptUserInterfaceDrop(Entity parent)
    {
        const auto* payload = ImGui::AcceptDragDropPayload("HIMII_UI_ASSET");
        if (!payload || payload->DataSize != sizeof(AssetHandle) || !m_CommandHistory)
            return;
        const auto handle = *static_cast<const AssetHandle*>(payload->Data);
        auto manager = ResourceSystem::GetAssetManager();
        auto asset = manager ? std::dynamic_pointer_cast<UserInterfaceAsset>(manager->GetAsset(handle)) : nullptr;
        const bool widget = static_cast<uint64_t>(m_UserInterfaceRoot) != 0;
        if (!asset || (widget ? !UserInterfaceAsset::CanEmbed(m_UserInterfaceAsset, handle)
                              : asset->GetKind() != UserInterfaceKind::Screen))
        {
            HIMII_CORE_WARNING("Cannot place UI asset. Use screens in scenes and non-cyclic widgets in UI documents.");
            return;
        }
        if (widget && !parent)
            parent = m_Context->GetEntityByUUID(m_UserInterfaceRoot);
        if (!widget && parent && parent.HasComponent<RectTransformComponent>())
            return;
        Entity root = asset->GetScene()->GetEntityByUUID(asset->GetRoot());
        const auto size = root.GetComponent<RectTransformComponent>().SizeDelta;
        CreateEntityFromMenu(root.GetName(), [widget, handle, size](const Ref<Scene>& scene, const std::string& name)
        {
            if (widget)
            {
                auto entity = scene->CreateUIEntity(name);
                entity.AddComponent<UserInterfaceWidgetComponent>().Widget = handle;
                entity.GetComponent<RectTransformComponent>().SizeDelta = glm::max(size, glm::vec2(1.0f));
                return entity;
            }
            auto entity = scene->CreateEntity(name);
            entity.AddComponent<UserInterfaceScreenComponent>().Screen = handle;
            return entity;
        }, parent);
    }

    void SceneHierarchyPanel::DrawHierarchy()
    {
        GetSelectedEntity();
        const float buttonSize = ImGui::GetFrameHeight();
        ImGui::SetNextItemWidth(std::max(1.0f, ImGui::GetContentRegionAvail().x - buttonSize - ImGui::GetStyle().ItemSpacing.x));
        m_ExpandSearchResults = ImGui::InputTextWithHint("##EntitySearch", "Search entities...",
                m_EntitySearch.data(), m_EntitySearch.size(), ImGuiInputTextFlags_EscapeClearsAll);
        ImGui::SameLine();
        if (ImGui::Button("+", ImVec2(buttonSize, buttonSize)))
            ImGui::OpenPopup("CreateEntity");
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal))
            ImGui::SetTooltip("Create entity");
        if (ImGui::BeginPopup("CreateEntity"))
        {
            DrawCreateEntityMenu();
            ImGui::EndPopup();
        }

        const std::string search = m_EntitySearch.data();
        m_FilteredEntities.clear();
        size_t matches = 0;
        if (!search.empty())
        {
            auto entities = m_Context->GetAllEntitiesWith<TagComponent>();
            for (auto handle : entities)
            {
                if (!ContainsCaseInsensitive(entities.get<TagComponent>(handle).Tag, search))
                    continue;
                ++matches;
                Entity current(handle, m_Context.get());
                while (current && m_FilteredEntities.insert(current.GetUUID()).second)
                    current = m_Context->GetParentEntity(current);
            }
        }

        if (m_SelectionContext && ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)
            && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F2, false)
            && (search.empty() || m_FilteredEntities.count(m_SelectionContext.GetUUID())))
            BeginRename(m_SelectionContext);

        const float footerHeight = ImGui::GetTextLineHeightWithSpacing();
        if (ImGui::BeginChild("##EntityTree", ImVec2(0, -footerHeight)))
        {
            // 搜索树使用独立的展开状态，清空搜索时恢复原来的层级视图。
            ImGui::PushID(search.empty() ? "Hierarchy" : "SearchResults");
            ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(4, 1));
            ImGui::PushStyleColor(ImGuiCol_TreeLines, ImGui::GetColorU32(ImGuiCol_Text, 0.22f));
            ImGui::PushStyleColor(ImGuiCol_Header, ImGui::GetStyle().Colors[ImGuiCol_HeaderActive]);
            m_VisibleRows.clear();
            m_ClickedRow = {};
            DrawHierarchyRoots(false);
            DrawHierarchyRoots(true);
            if (m_ClickedRow)
                SelectHierarchyRow(m_ClickedRow);
            if (m_DeleteRequested)
            {
                m_DeleteRequested = false;
                DeleteSelection();
            }
            ImGui::PopStyleColor(2);
            ImGui::PopStyleVar();
            ImGui::PopID();

            if (!search.empty() && matches == 0)
                ImGui::TextDisabled("No matching entities");

            if (ImGui::BeginPopupContextWindow(nullptr,
                    ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                DrawCreateEntityMenu();
                ImGui::EndPopup();
            }
        }
        ImGui::EndChild();

        if (ImGui::BeginDragDropTarget())
        {
            AcceptUserInterfaceDrop();
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(m_EntityPayload.c_str()))
            {
                UUID draggedEntityIdentifier = *static_cast<const UUID*>(payload->Data);
                Entity draggedEntity = m_Context->GetEntityByUUID(draggedEntityIdentifier);
                HandleEntityReparent(draggedEntity, {});
            }
            ImGui::EndDragDropTarget();
        }

        const size_t total = m_Context->GetAllEntitiesWith<TagComponent>().size();
        if (m_Selection.size() > 1)
            ImGui::TextDisabled("%zu selected / %zu entities", m_Selection.size(), total);
        else if (search.empty())
            ImGui::TextDisabled("%zu %s", total, total == 1 ? "entity" : "entities");
        else
            ImGui::TextDisabled("%zu / %zu matched", matches, total);
    }

    void SceneHierarchyPanel::OnImGuiRender()
    {
        GetSelectedEntity();

        if (ImGui::Begin("Scene Hierarchy", nullptr, ImGuiWindowFlags_NoCollapse) && m_Context)
            DrawHierarchy();
        ImGui::End();

        EditorLayoutDefaults::ConstrainInspectorWindow();
        ImGui::Begin("Properties", nullptr, ImGuiWindowFlags_NoCollapse);
        DrawProperties();
        ImGui::End();
    }

    void SceneHierarchyPanel::DrawProperties()
    {
        m_EditingTag = false;
        GetSelectedEntity();
        BeginInspectorPropertiesStyle();

        Entity inspectedEntity;
        if (m_Context && static_cast<uint64_t>(m_LockedEntityIdentifier) != 0)
            inspectedEntity = m_Context->GetEntityByUUID(m_LockedEntityIdentifier);
        if (!inspectedEntity)
        {
            m_LockedEntityIdentifier = 0;
            inspectedEntity = m_SelectionContext;
        }
        if (inspectedEntity)
        {
            ImGui::PushID(reinterpret_cast<void*>(static_cast<uintptr_t>(inspectedEntity.GetUUID())));
            m_InspectorTargets = m_CommandHistory && !static_cast<uint64_t>(m_LockedEntityIdentifier)
                    ? GetSelectedEntities() : std::vector<Entity>{inspectedEntity};
            if (m_InspectorTargets.empty())
                m_InspectorTargets.push_back(inspectedEntity);
            DrawComponents(inspectedEntity);

            if (ImGui::BeginPopupContextWindow("PropertiesMenu",
                    ImGuiPopupFlags_MouseButtonRight | ImGuiPopupFlags_NoOpenOverItems))
            {
                DrawAddComponentMenu(inspectedEntity);
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }

        EndInspectorPropertiesStyle();
        if (!ImGui::IsAnyItemActive())
            FinishInspectorEdit();
    }

    void SceneHierarchyPanel::FinishInspectorEdit()
    {
        if (m_PendingInspectorChange && m_CommandHistory)
            m_CommandHistory->Execute(std::move(m_PendingInspectorChange));
    }

    std::string SceneHierarchyPanel::BuildUniqueSiblingName(const std::string &baseName, Entity parentEntity,
                                                            bool userInterfaceEntity) const
    {
        if (!m_Context)
            return baseName;

        auto siblingNameExists = [&](const std::string &candidateName)
        {
            if (parentEntity)
            {
                for (UUID childIdentifier : m_Context->GetEntityChildren(parentEntity))
                {
                    Entity childEntity = m_Context->GetEntityByUUID(childIdentifier);
                    if (childEntity && childEntity.GetComponent<TagComponent>().Tag == candidateName)
                        return true;
                }
                return false;
            }

            for (Entity rootEntity : m_Context->GetRootEntities(userInterfaceEntity))
            {
                if (rootEntity.GetComponent<TagComponent>().Tag == candidateName)
                    return true;
            }
            return false;
        };

        if (!siblingNameExists(baseName))
            return baseName;

        for (uint32_t nameIndex = 1; ; ++nameIndex)
        {
            const std::string candidateName =
                    baseName + " (" + std::to_string(nameIndex) + ")";
            if (!siblingNameExists(candidateName))
                return candidateName;
        }
    }

    void SceneHierarchyPanel::CreateEntityFromMenu(
            const std::string &baseName,
            const std::function<Entity(const Ref<Scene>&, const std::string&)> &createEntityFunction,
            Entity parentEntity)
    {
        if (!m_Context)
            return;

        const bool userInterfaceEntity = parentEntity
                && parentEntity.HasComponent<RectTransformComponent>();
        if (userInterfaceEntity != (static_cast<uint64_t>(m_UserInterfaceRoot) != 0))
            return;

        const std::string uniqueName =
                BuildUniqueSiblingName(baseName, parentEntity, userInterfaceEntity);
        const UUID parentIdentifier = parentEntity ? parentEntity.GetUUID() : UUID(0);

        auto createAndSelectEntity =
                [this, createEntityFunction, uniqueName, parentIdentifier](const Ref<Scene> &scene)
                {
                    Entity createdEntity = createEntityFunction(scene, uniqueName);
                    if (!createdEntity)
                        return Entity{};

                    Entity resolvedParent;
                    if (static_cast<uint64_t>(parentIdentifier) != 0)
                    {
                        resolvedParent = scene->GetEntityByUUID(parentIdentifier);
                    }

                    if (resolvedParent)
                        scene->SetEntityParent(createdEntity, resolvedParent, false);

                    SetSelectedEntity(createdEntity);
                    return createdEntity;
                };

        if (m_CommandHistory)
        {
            m_CommandHistory->Execute(
                    CreateScope<CreateEntityCommand>(m_Context, createAndSelectEntity));
        }
        else
        {
            createAndSelectEntity(m_Context);
        }
    }

    void SceneHierarchyPanel::DrawCreateEntityMenu(Entity parentEntity)
    {
        if (!m_Context)
            return;

        if (static_cast<uint64_t>(m_UserInterfaceRoot))
        {
            if (!parentEntity)
                parentEntity = m_Context->GetEntityByUUID(m_UserInterfaceRoot);
            if (!parentEntity || !parentEntity.HasComponent<RectTransformComponent>())
                return;

            if (ImGui::MenuItem("Create Empty"))
            {
                CreateEntityFromMenu(
                        "Empty UI Entity",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            return scene->CreateUIEntity(name);
                        },
                        parentEntity);
            }
            if (ImGui::BeginMenu("Layout"))
            {
                const char* names[] = {"Horizontal Layout", "Vertical Layout", "Grid Layout"};
                for (int direction = 0; direction < 3; ++direction)
                {
                    if (ImGui::MenuItem(names[direction]))
                        CreateEntityFromMenu(names[direction], [direction](const Ref<Scene>& scene, const std::string& name)
                        {
                            Entity container = scene->CreateUIEntity(name);
                            container.GetComponent<RectTransformComponent>().SizeDelta = {480, 320};
                            container.AddComponent<UserInterfaceLayoutComponent>().Direction = direction;
                            return container;
                        }, parentEntity);
                }
                ImGui::EndMenu();
            }
            if (ImGui::MenuItem("Image"))
            {
                CreateEntityFromMenu("Image", [](const Ref<Scene>& scene, const std::string& name)
                {
                    Entity image = scene->CreateUIEntity(name);
                    image.AddComponent<UIImageComponent>();
                    return image;
                }, parentEntity);
            }
            if (ImGui::MenuItem("Text"))
            {
                CreateEntityFromMenu(
                        "Text",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateUIEntity(name);
                            auto &text = entity.AddComponent<UITextComponent>();
                            text.FontAsset = Font::GetDefault();
                            text.FontSize = 48.0f;
                            auto &rectTransform = entity.GetComponent<RectTransformComponent>();
                            rectTransform.SizeDelta = glm::vec2(300.0f, 100.0f);
                            rectTransform.ResolvedSize = rectTransform.SizeDelta;
                            return entity;
                        },
                        parentEntity);
            }
            const auto createControl = [&](const char* label, glm::vec2 size, auto component)
            {
                if (ImGui::MenuItem(label))
                    CreateEntityFromMenu(label, [=](const Ref<Scene>& scene, const std::string& name)
                    {
                        Entity control = scene->CreateUIEntity(name);
                        control.GetComponent<RectTransformComponent>().SizeDelta = size;
                        control.AddComponent<decltype(component)>();
                        if constexpr (std::is_same_v<decltype(component), UIScrollViewComponent>)
                        {
                            auto& layout = control.AddComponent<UserInterfaceLayoutComponent>();
                            layout.Direction = UserInterfaceLayoutComponent::Vertical;
                            layout.FillWidth = true;
                            layout.PaddingLeft = layout.PaddingRight = 10;
                            layout.PaddingTop = layout.PaddingBottom = 8;
                        }
                        return control;
                    }, parentEntity);
            };
            createControl("Toggle", {180, 36}, UIToggleComponent{});
            createControl("Slider", {240, 32}, UISliderComponent{});
            createControl("Input Field", {260, 40}, UIInputFieldComponent{});
            createControl("Dropdown", {220, 40}, UIDropdownComponent{});
            createControl("Scroll View", {320, 240}, UIScrollViewComponent{});
            if (ImGui::MenuItem("Button"))
            {
                CreateEntityFromMenu(
                        "Button",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            return scene->CreateUIButtonEntity(name);
                        },
                        parentEntity);
            }
            return;
        }

        if (parentEntity && parentEntity.HasComponent<RectTransformComponent>())
            return;

        if (ImGui::MenuItem("Create Empty"))
        {
            CreateEntityFromMenu("Empty Entity", [](const Ref<Scene>& scene, const std::string& name)
            {
                return scene->CreateEntity(name);
            }, parentEntity);
        }

        if (ImGui::BeginMenu("2D Object"))
        {
            if (ImGui::MenuItem("Sprite"))
            {
                CreateEntityFromMenu(
                        "Sprite",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateEntity(name);
                            entity.AddComponent<SpriteRendererComponent>();
                            return entity;
                        },
                        parentEntity);
            }
            if (ImGui::MenuItem("Circle"))
            {
                CreateEntityFromMenu(
                        "Circle",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateEntity(name);
                            entity.AddComponent<CircleRendererComponent>();
                            return entity;
                        },
                        parentEntity);
            }
            if (ImGui::MenuItem("Tilemap"))
            {
                CreateEntityFromMenu(
                        "Tilemap",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateEntity(name);
                            entity.AddComponent<TilemapComponent>();
                            return entity;
                        },
                        parentEntity);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("3D Object"))
        {
            const auto drawMeshCreationEntry =
                    [this, parentEntity](const char *label, MeshComponent::MeshType meshType)
                    {
                        if (!ImGui::MenuItem(label))
                            return;
                        CreateEntityFromMenu(
                                label,
                                [meshType](const Ref<Scene> &scene, const std::string &name)
                                {
                                    Entity entity = scene->CreateEntity(name);
                                    entity.AddComponent<MeshComponent>().Type = meshType;
                                    return entity;
                                },
                                parentEntity);
                    };

            drawMeshCreationEntry("Cube", MeshComponent::MeshType::Cube);
            drawMeshCreationEntry("Plane", MeshComponent::MeshType::Plane);
            drawMeshCreationEntry("Sphere", MeshComponent::MeshType::Sphere);
            drawMeshCreationEntry("Capsule", MeshComponent::MeshType::Capsule);
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Lights"))
        {
            if (ImGui::MenuItem("Directional Light"))
            {
                CreateEntityFromMenu(
                        "Directional Light",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateEntity(name);
                            entity.GetComponent<TransformComponent>().Rotation =
                                    glm::radians(glm::vec3(50.0f, -30.0f, 0.0f));
                            entity.AddComponent<LightComponent>();
                            return entity;
                        },
                        parentEntity);
            }
            if (ImGui::MenuItem("Point Light"))
            {
                CreateEntityFromMenu(
                        "Point Light",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateEntity(name);
                            auto &lightComponent = entity.AddComponent<LightComponent>();
                            lightComponent.Type = LightType::Point;
                            lightComponent.Range = 10.0f;
                            lightComponent.CastShadows = false;
                            return entity;
                        },
                        parentEntity);
            }
            if (ImGui::MenuItem("Environment"))
            {
                CreateEntityFromMenu(
                        "Environment",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateEntity(name);
                            entity.AddComponent<EnvironmentComponent>();
                            return entity;
                        },
                        parentEntity);
            }
            ImGui::EndMenu();
        }

        if (ImGui::BeginMenu("Visual Effects"))
        {
            if (ImGui::MenuItem("Particle Emitter"))
            {
                CreateEntityFromMenu(
                        "Particle Emitter",
                        [](const Ref<Scene> &scene, const std::string &name)
                        {
                            Entity entity = scene->CreateEntity(name);
                            entity.AddComponent<ParticleEmitterComponent>();
                            return entity;
                        },
                        parentEntity);
            }
            ImGui::EndMenu();
        }

        if (ImGui::MenuItem("Camera"))
        {
            CreateEntityFromMenu(
                    "Camera",
                    [](const Ref<Scene> &scene, const std::string &name)
                    {
                        Entity entity = scene->CreateEntity(name);
                        entity.AddComponent<CameraComponent>();
                        return entity;
                    },
                    parentEntity);
        }
    }

    void SceneHierarchyPanel::DrawEntityNode(Entity entity)
    {
        if (!entity)
            return;

        const UUID entityIdentifier = entity.GetUUID();
        const bool filtering = m_EntitySearch[0] != 0;
        if (filtering && !m_FilteredEntities.count(entityIdentifier))
            return;

        auto &tag = entity.GetComponent<TagComponent>().Tag;
        // 在遍历中改变父级会重建层级缓存。
        const auto children = m_Context->GetEntityChildren(entity);
        const bool hasChildren = filtering
                ? std::any_of(children.begin(), children.end(), [this](UUID child) { return m_FilteredEntities.count(child); })
                : !children.empty();
        const bool isUserInterfaceEntity = entity.HasComponent<RectTransformComponent>();
        const bool isOrphanUserInterface =
                isUserInterfaceEntity && !static_cast<uint64_t>(m_UserInterfaceRoot) && !m_Context->IsEntityUnderCanvas(entity);

        m_VisibleRows.push_back(entity);
        const bool selected = m_SelectedHandles.count(static_cast<uint32_t>(entity)) != 0;
        ImGuiTreeNodeFlags flags =
                (selected ? ImGuiTreeNodeFlags_Selected : 0) | ImGuiTreeNodeFlags_OpenOnArrow;
        flags |= ImGuiTreeNodeFlags_SpanFullWidth | ImGuiTreeNodeFlags_DrawLinesToNodes
                 | ImGuiTreeNodeFlags_FramePadding;
        const bool renaming = m_RenameTarget == entityIdentifier;
        if (renaming)
            flags |= ImGuiTreeNodeFlags_AllowOverlap;
        if (!hasChildren)
            flags |= ImGuiTreeNodeFlags_Leaf;
        else if (filtering && m_ExpandSearchResults)
            ImGui::SetNextItemOpen(true);
        else if (m_FocusRename || m_RevealSelection)
        {
            for (Entity parent = m_Context->GetParentEntity(m_SelectionContext); parent;
                 parent = m_Context->GetParentEntity(parent))
            {
                if (parent == entity)
                {
                    ImGui::SetNextItemOpen(true);
                    break;
                }
            }
        }
        else if (filtering)
            flags |= ImGuiTreeNodeFlags_DefaultOpen;

        const float iconLeft = ImGui::GetCursorScreenPos().x + ImGui::GetTreeNodeToLabelSpacing();
        const float fontSize = ImGui::GetFontSize();
        const bool opened = ImGui::TreeNodeEx(reinterpret_cast<void*>(static_cast<uintptr_t>(entityIdentifier)),
                                              flags, "%s", "");
        const ImVec2 rowMinimum = ImGui::GetItemRectMin();
        const ImVec2 rowMaximum = ImGui::GetItemRectMax();
        const float middle = (rowMinimum.y + rowMaximum.y) * 0.5f;
        const float labelLeft = iconLeft + fontSize + ImGui::GetStyle().ItemInnerSpacing.x;
        if (ImGui::IsItemVisible())
        {
            DrawEntityIcon(ImVec2(iconLeft + fontSize * 0.5f, middle));
            if (!renaming)
            {
                const ImU32 color = isOrphanUserInterface ? IM_COL32(255, 140, 51, 255)
                                                         : ImGui::GetColorU32(ImGuiCol_Text);
                ImGui::GetWindowDrawList()->AddText(ImVec2(labelLeft, middle - fontSize * 0.5f),
                                                   color, tag.c_str());
                if (isOrphanUserInterface)
                    ImGui::GetWindowDrawList()->AddText(
                            ImVec2(labelLeft + ImGui::CalcTextSize(tag.c_str()).x, middle - fontSize * 0.5f),
                            color, " (needs Canvas)");
            }
        }

        if (ImGui::IsItemHovered() && isOrphanUserInterface)
            ImGui::SetTooltip("UI entities only render under a Canvas. Drag onto Canvas.");

        if (m_RevealSelection && entity == m_SelectionContext)
        {
            if (!ImGui::IsItemVisible())
                ImGui::SetScrollHereY(0.5f);
            m_RevealSelection = false;
        }
        if (ImGui::IsItemClicked() && !ImGui::IsItemToggledOpen())
            m_ClickedRow = entity;

        if (!renaming && ImGui::BeginDragDropSource(ImGuiDragDropFlags_None))
        {
            ImGui::SetDragDropPayload(m_EntityPayload.c_str(), &entityIdentifier, sizeof(UUID));
            ImGui::TextUnformatted(tag.c_str());
            ImGui::EndDragDropSource();
        }

        if (ImGui::BeginDragDropTarget())
        {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload(m_EntityPayload.c_str()))
            {
                UUID draggedEntityIdentifier = *static_cast<const UUID*>(payload->Data);
                Entity draggedEntity = m_Context->GetEntityByUUID(draggedEntityIdentifier);
                HandleEntityReparent(draggedEntity, entity);
            }
            AcceptUserInterfaceDrop(entity);
            if (m_CommandHistory)
                AcceptScriptDrop({entity});
            ImGui::EndDragDropTarget();
        }

        bool entityDeleted = false;
        if (ImGui::BeginPopupContextItem())
        {
            if (ImGui::MenuItem("Rename", "F2"))
                BeginRename(entity);

            if ((!isUserInterfaceEntity || static_cast<uint64_t>(m_UserInterfaceRoot)) && ImGui::BeginMenu("Create"))
            {
                DrawCreateEntityMenu(entity);
                ImGui::EndMenu();
            }

            ImGui::Separator();
            if (ImGui::MenuItem("Save as Prefab...", nullptr, false, m_PrefabAuthoringEnabled))
            {
                std::string filePath = FileDialog::SaveFile("Himii Prefab (*.hprefab)\0*.hprefab\0");
                if (!filePath.empty())
                {
                    if (PrefabSerializer::Save(m_Context, entity, filePath))
                    {
                        if (Project::GetActive())
                        {
                            std::filesystem::path relativePath =
                                    std::filesystem::relative(filePath, Project::GetAssetDirectory());
                            if (auto assetManager = ResourceSystem::GetAssetManager())
                                assetManager->ImportAsset(relativePath);
                        }
                    }
                }
            }

            if (!static_cast<uint64_t>(m_UserInterfaceRoot) && ImGui::MenuItem("Unparent"))
            {
                HandleEntityReparent(entity, {});
            }

            if (ImGui::MenuItem("Delete Entity", nullptr, false, entity.GetUUID() != m_UserInterfaceRoot))
                entityDeleted = true;

            ImGui::EndPopup();
        }

        if (renaming)
        {
            const bool rowVisible = ImGui::IsRectVisible(rowMinimum, rowMaximum);
            ImGui::SetCursorScreenPos(ImVec2(labelLeft, rowMinimum.y));
            ImGui::SetNextItemWidth(std::max(1.0f, rowMaximum.x - labelLeft));
            const bool focusing = m_FocusRename;
            if (focusing)
            {
                if (!rowVisible)
                    ImGui::SetScrollHereY();
                ImGui::SetKeyboardFocusHere();
                m_FocusRename = false;
            }
            const bool accepted = ImGui::InputText("##Rename", m_RenameBuffer.data(), m_RenameBuffer.size(),
                    ImGuiInputTextFlags_AutoSelectAll | ImGuiInputTextFlags_EnterReturnsTrue);
            const bool cancelled = ImGui::IsKeyPressed(ImGuiKey_Escape);
            if (accepted || cancelled || (!focusing && !ImGui::IsItemActive()))
            {
                const std::string name = m_RenameBuffer.data();
                if (!cancelled && name.find_first_not_of(" \t") != std::string::npos && name != tag)
                {
                    if (m_CommandHistory)
                        m_CommandHistory->Execute(CreateScope<ModifyEntityTagCommand>(
                                m_Context, entityIdentifier, tag, name));
                    else
                        tag = name;
                }
                m_RenameTarget = 0;
            }
        }

        if (opened)
        {
            for (UUID childIdentifier : children)
                DrawEntityNode(m_Context->GetEntityByUUID(childIdentifier));
            ImGui::TreePop();
        }

        if (entityDeleted)
        {
            if (!selected)
                SetSelectedEntity(entity);
            m_DeleteRequested = true;
        }
    }

    void SceneHierarchyPanel::DrawComponents(Entity entity)
    {
        const float fontSize = ImGui::GetFontSize();
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(6, 5));
        const float height = ImGui::GetFrameHeight();
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        DrawEntityIcon(ImVec2(origin.x + fontSize * 0.5f, origin.y + height * 0.5f));
        ImGui::Dummy(ImVec2(fontSize, height));
        ImGui::SameLine();

        if (m_InspectorTargets.size() > 1)
        {
            ImGui::AlignTextToFramePadding();
            ImGui::Text("%zu entities selected", m_InspectorTargets.size());
            ImGui::SameLine();
            ImGui::Dummy(ImVec2(std::max(1.0f, ImGui::GetContentRegionAvail().x - height
                                               - ImGui::GetStyle().ItemSpacing.x), height));
        }
        else
        {
            auto& tag = entity.GetComponent<TagComponent>().Tag;
            std::vector<char> buffer(tag.begin(), tag.end());
            buffer.resize(tag.size() + 256, '\0');
            ImGui::SetNextItemWidth(std::max(1.0f, ImGui::GetContentRegionAvail().x - height - ImGui::GetStyle().ItemSpacing.x));
            const bool edited = ImGui::InputText("##EntityName", buffer.data(), buffer.size());
            if (ImGui::IsItemActivated())
                m_TagEditStartValue = tag;
            if (edited)
                tag = buffer.data();
            m_EditingTag = ImGui::IsItemActive() && tag != m_TagEditStartValue;
            if (ImGui::IsItemDeactivatedAfterEdit() && tag != m_TagEditStartValue && m_CommandHistory)
                m_CommandHistory->Execute(CreateScope<ModifyEntityTagCommand>(
                        m_Context, entity.GetUUID(), m_TagEditStartValue, tag));
        }

        if (m_CommandHistory && ImGui::BeginDragDropTarget())
        {
            AcceptScriptDrop(m_InspectorTargets);
            ImGui::EndDragDropTarget();
        }

        ImGui::SameLine();
        const bool locked = static_cast<uint64_t>(m_LockedEntityIdentifier) != 0;
        if (DrawEditorToggleButton("##LockInspector", locked, ImVec2(height, height),
                                   locked ? "Unlock Properties" : "Lock Properties to this entity"))
            m_LockedEntityIdentifier = locked ? UUID(0) : entity.GetUUID();
        const ImVec2 minimum = ImGui::GetItemRectMin();
        const float unit = height / 24.0f;
        auto point = [minimum, unit](float x, float y)
        {
            return ImVec2(minimum.x + x * unit, minimum.y + y * unit);
        };
        ImDrawList* drawing = ImGui::GetWindowDrawList();
        const ImU32 color = ImGui::GetColorU32(ImGuiCol_Text);
        drawing->AddRect(point(6, 10), point(18, 20), color, 2 * unit, 0, 1.5f * unit);
        drawing->AddLine(point(12, 14), point(12, 17), color, 1.5f * unit);
        drawing->PathLineTo(point(8, 10));
        drawing->PathArcTo(point(12, 7), 4 * unit, 3.14159265f, 6.28318531f);
        if (locked)
            drawing->PathLineTo(point(16, 10));
        drawing->PathStroke(color, ImDrawFlags_None, 1.5f * unit);
        ImGui::PopStyleVar();
        ImGui::Spacing();

        const float buttonSize = ImGui::GetFrameHeight();
        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const bool searching = m_PropertySearch[0] != 0;
        ImGui::SetNextItemWidth(std::max(1.0f, ImGui::GetContentRegionAvail().x
                                               - (buttonSize + spacing) * (searching ? 3 : 2)));
        ImGui::InputTextWithHint("##PropertySearch", "Search components or properties...",
                                 m_PropertySearch.data(), m_PropertySearch.size(), ImGuiInputTextFlags_EscapeClearsAll);
        if (searching)
        {
            ImGui::SameLine();
            if (ImGui::Button("x##ClearSearch", ImVec2(buttonSize, buttonSize)))
                m_PropertySearch.fill(0);
            DrawInspectorTooltipIfHovered("Clear search");
        }
        auto drawExpansionButton = [&](bool expand)
        {
            ImGui::SameLine();
            if (ImGui::ArrowButton(expand ? "##ExpandAll" : "##CollapseAll", expand ? ImGuiDir_Down : ImGuiDir_Right))
            {
                m_PropertySearch.fill(0);
                for (const auto& entry : ComponentInspectorRegistry::Get().GetEntries())
                    m_ComponentExpansion[entry.componentTypeKey] = expand;
            }
            DrawInspectorTooltipIfHovered(expand ? "Expand all" : "Collapse all");
        };
        drawExpansionButton(true);
        drawExpansionButton(false);
        ImGui::Spacing();

        ComponentInspectorDrawContext componentInspectorDrawContext;
        componentInspectorDrawContext.search = m_PropertySearch.data();
        componentInspectorDrawContext.expansion = &m_ComponentExpansion;
        componentInspectorDrawContext.labelWidth = &m_PropertyLabelWidth;
        componentInspectorDrawContext.revealAsset = [this](const std::filesystem::path& path)
        {
            m_RevealRequest = path;
        };
        componentInspectorDrawContext.scene = m_Context;
        componentInspectorDrawContext.userInterfaceAsset = m_UserInterfaceAsset;
        componentInspectorDrawContext.requestUserInterfaceEditor = [this](AssetHandle handle) { m_UserInterfaceRequest = handle; };
        componentInspectorDrawContext.userInterfaceDocument = static_cast<uint64_t>(m_UserInterfaceRoot) != 0;
        componentInspectorDrawContext.entity = entity;
        componentInspectorDrawContext.commandHistory = m_CommandHistory;

        componentInspectorDrawContext.getComponentIcon = [this](const std::string& iconKey)
        {
            auto iterator = m_ComponentIcons.find(iconKey);
            if (iterator != m_ComponentIcons.end())
                return iterator->second;
            return Ref<Texture2D>{};
        };

        componentInspectorDrawContext.requestTextureInspector = [this](AssetHandle handle)
        {
            m_TextureInspectorRequest = handle;
        };

        componentInspectorDrawContext.requestParticleEmitterEditor = [this](AssetHandle handle)
        {
            m_ParticleEmitterEditorRequest = handle;
        };

        componentInspectorDrawContext.requestMaterialEditor = [this](AssetHandle handle)
        {
            m_MaterialEditorRequest = handle;
        };

        componentInspectorDrawContext.requestAnimationEditor =
            [this](const std::filesystem::path& animationEditorPath)
        {
            m_AnimationEditorRequest = animationEditorPath;
        };

        componentInspectorDrawContext.requestTileMapEditor = [this](AssetHandle handle)
        {
            m_TileMapEditorRequest = handle;
        };

        componentInspectorDrawContext.targets = m_InspectorTargets;
        componentInspectorDrawContext.clipboard = &m_ComponentClipboard;
        componentInspectorDrawContext.recordChange = [this](Scope<IEditorCommand> change)
        {
            if (m_PendingInspectorChange && m_PendingInspectorChange->TryMerge(*change))
                return;
            if (m_PendingInspectorChange)
                m_CommandHistory->Execute(std::move(m_PendingInspectorChange));
            m_PendingInspectorChange = std::move(change);
        };
        ComponentInspectorRegistry::Get().DrawAll(componentInspectorDrawContext);

        ImGui::Spacing();
        const float available = ImGui::GetContentRegionAvail().x;
        const float width = std::min(available, fontSize * 15.0f);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (available - width) * 0.5f);
        if (DrawEditorToggleButton("+  Add Component", ImGui::IsPopupOpen("AddComponent"),
                                   ImVec2(width, height), nullptr))
        {
            m_AddComponentSearchBuffer.fill('\0');
            ImGui::OpenPopup("AddComponent");
        }
        if (m_CommandHistory && ImGui::BeginDragDropTarget())
        {
            AcceptScriptDrop(m_InspectorTargets);
            ImGui::EndDragDropTarget();
        }
        if (ImGui::BeginPopup("AddComponent"))
        {
            if (ImGui::IsWindowAppearing())
                ImGui::SetKeyboardFocusHere();
            ImGui::SetNextItemWidth(fontSize * 17.0f);
            ImGui::InputTextWithHint("##AddComponentSearch", "Search components...",
                                     m_AddComponentSearchBuffer.data(), m_AddComponentSearchBuffer.size());
            ImGui::Separator();
            DrawAddComponentMenu(entity, m_AddComponentSearchBuffer.data());
            ImGui::EndPopup();
        }
    }

    void SceneHierarchyPanel::AttachScript(const std::vector<Entity>& targets, const std::string& name)
    {
        if (!m_Context || !m_CommandHistory || name.empty())
            return;
        auto group = CreateScope<EditorCommandGroup>();
        group->Description = "Attach " + name;
        bool attached = false;
        for (auto target : targets)
        {
            if (!target)
                continue;
            if (target.HasComponent<ScriptComponent>())
            {
                if (!target.GetComponent<ScriptComponent>().ClassName.empty())
                    continue;
                group->Add(ComponentPresenceCommand::Capture<ScriptComponent>(m_Context, target, false));
                target.RemoveComponent<ScriptComponent>();
            }
            target.AddComponent<ScriptComponent>().ClassName = name;
            group->Add(ComponentPresenceCommand::Capture<ScriptComponent>(m_Context, target, true));
            attached = true;
        }
        if (attached)
            m_CommandHistory->Execute(std::move(group));
        else
            HIMII_CORE_WARNING("This entity already has a script. Use the Script field to replace it.");
    }

    void SceneHierarchyPanel::AcceptScriptDrop(const std::vector<Entity>& targets)
    {
        if (auto* payload = ImGui::AcceptDragDropPayload(ScriptSource::DragPayload))
        {
            const auto name = ScriptSource::DroppedClass(static_cast<const char*>(payload->Data));
            if (name.empty())
                HIMII_CORE_WARNING("No unique Entity class found. Choose a compiled class in the Script field.");
            else
                AttachScript(targets, name);
        }
    }

    void SceneHierarchyPanel::DrawScriptEntries(const std::string& search)
    {
        if (!m_CommandHistory)
            return;
        const bool available = std::any_of(m_InspectorTargets.begin(), m_InspectorTargets.end(), [](Entity target)
        {
            return !target.HasComponent<ScriptComponent>() || target.GetComponent<ScriptComponent>().ClassName.empty();
        });
        if (!available)
        {
            if (ContainsCaseInsensitive("Script", search))
                ImGui::TextDisabled("Script already attached");
            return;
        }
        DisplayAddComponentEntry<ScriptComponent>(m_InspectorTargets.back(), "Script", search);
        if (!static_cast<uint64_t>(m_UserInterfaceRoot) && ContainsCaseInsensitive("Create C# Script", search) && ImGui::MenuItem("Create C# Script..."))
        {
            std::vector<UUID> identifiers;
            for (auto target : m_InspectorTargets)
                identifiers.push_back(target.GetUUID());
            m_CreateScript = [this, scene = m_Context, identifiers](const std::string& name)
            {
                if (scene != m_Context || !m_CommandHistory)
                    return;
                std::vector<Entity> targets;
                for (auto identifier : identifiers)
                    if (Entity target = scene->GetEntityByUUID(identifier))
                        targets.push_back(target);
                AttachScript(targets, name);
            };
        }
        for (const auto& name : ScriptEngine::GetEntityClassNames())
            if (ContainsCaseInsensitive(name, search) && ImGui::MenuItem(name.c_str()))
                AttachScript(m_InspectorTargets, name);
    }

    void SceneHierarchyPanel::DrawAddComponentMenu(Entity entity,
                                                   const std::string &searchFilter)
    {
        if (!entity)
            return;

        if (m_CommandHistory && m_ComponentClipboard.has_value() && searchFilter.empty())
        {
            ComponentInspectorDrawContext context;
            context.scene = m_Context;
            context.targets = m_InspectorTargets;
            context.commandHistory = m_CommandHistory;
            context.clipboard = &m_ComponentClipboard;
            context.userInterfaceDocument = static_cast<uint64_t>(m_UserInterfaceRoot) != 0;
            auto& registry = ComponentInspectorRegistry::Get();
            if (ImGui::MenuItem("Paste Component As New", nullptr, false, registry.PasteAsNew(context, false)))
                registry.PasteAsNew(context, true);
            ImGui::Separator();
        }
        const bool userInterfaceEntity = entity.HasComponent<RectTransformComponent>();
        if (std::any_of(m_InspectorTargets.begin(), m_InspectorTargets.end(), [=](Entity target)
            { return target.HasComponent<RectTransformComponent>() != userInterfaceEntity; }))
        {
            DrawScriptEntries(searchFilter);
            DisplayAddComponentEntry<SoundPlayerComponent>(entity, "Sound Player", searchFilter);
            return;
        }

        const auto drawRenderingEntries = [this, entity, &searchFilter]()
        {
            DisplayAddComponentEntry<UserInterfaceScreenComponent>(entity, "UI Screen", searchFilter);
            DisplayAddComponentEntry<CameraComponent>(entity, "Camera", searchFilter);
            DisplayAddComponentEntry<SpriteRendererComponent>(entity, "Sprite Renderer", searchFilter);
            DisplayAddComponentEntry<CircleRendererComponent>(entity, "Circle Renderer", searchFilter);
            DisplayAddComponentEntry<MeshComponent>(entity, "Mesh Renderer", searchFilter);
            DisplayAddComponentEntry<LightComponent>(entity, "Light", searchFilter);
            DisplayAddComponentEntry<EnvironmentComponent>(entity, "Environment", searchFilter);
            DisplayAddComponentEntry<ParticleEmitterComponent>(entity, "Particle Emitter", searchFilter);
        };
        const auto drawPhysicsEntries = [this, entity, &searchFilter]()
        {
            DisplayAddComponentEntry<Rigidbody2DComponent>(entity, "Rigidbody 2D", searchFilter);
            DisplayAddComponentEntry<BoxCollider2DComponent>(entity, "Box Collider 2D", searchFilter);
            DisplayAddComponentEntry<CircleCollider2DComponent>(entity, "Circle Collider 2D", searchFilter);
        };
        const auto drawAnimationEntries = [this, entity, &searchFilter]()
        {
            DisplayAddComponentEntry<SpriteAnimationComponent>(entity, "Sprite Animation", searchFilter);
        };
        const auto drawTilemapEntries = [this, entity, &searchFilter]()
        {
            DisplayAddComponentEntry<TilemapComponent>(entity, "Tilemap", searchFilter);
            DisplayAddComponentEntry<TilemapCollider2DComponent>(entity, "Tilemap Collider 2D", searchFilter);
        };
        const auto drawScriptingEntries = [this, entity, &searchFilter]()
        {
            DrawScriptEntries(searchFilter);
        };
        const auto drawAudioEntries = [this, entity, &searchFilter]()
        {
            DisplayAddComponentEntry<SoundPlayerComponent>(entity, "Sound Player", searchFilter);
        };
        const auto drawUserInterfaceEntries = [this, entity, &searchFilter]()
        {
            if (std::none_of(m_InspectorTargets.begin(), m_InspectorTargets.end(),
                    [](Entity target) { return target.HasComponent<UserInterfaceWidgetComponent>(); }))
                DisplayAddComponentEntry<UserInterfaceLayoutComponent>(entity, "UI Layout", searchFilter);
            if (static_cast<uint64_t>(m_UserInterfaceRoot) && std::none_of(m_InspectorTargets.begin(), m_InspectorTargets.end(),
                    [](Entity target) { return target.HasComponent<CanvasComponent>() || target.HasComponent<UserInterfaceLayoutComponent>(); }))
                DisplayAddComponentEntry<UserInterfaceWidgetComponent>(entity, "UI Widget", searchFilter);
            DisplayAddComponentEntry<UIImageComponent>(entity, "Image", searchFilter);
            DisplayAddComponentEntry<UITextComponent>(entity, "Text", searchFilter);
            const bool interactive = std::any_of(m_InspectorTargets.begin(), m_InspectorTargets.end(), [](Entity target)
            {
                return target.HasComponent<UIButtonComponent>()
                    || target.HasComponent<UIToggleComponent>()
                    || target.HasComponent<UISliderComponent>()
                    || target.HasComponent<UIInputFieldComponent>()
                    || target.HasComponent<UIDropdownComponent>()
                    || target.HasComponent<UIScrollViewComponent>();
            });
            if (!interactive)
            {
                DisplayAddComponentEntry<UIButtonComponent>(entity, "Button", searchFilter);
                DisplayAddComponentEntry<UIToggleComponent>(entity, "Toggle", searchFilter);
                DisplayAddComponentEntry<UISliderComponent>(entity, "Slider", searchFilter);
                DisplayAddComponentEntry<UIInputFieldComponent>(entity, "Input Field", searchFilter);
                DisplayAddComponentEntry<UIDropdownComponent>(entity, "Dropdown", searchFilter);
                DisplayAddComponentEntry<UIScrollViewComponent>(entity, "Scroll View", searchFilter);
            }
        };

        if (!searchFilter.empty())
        {
            if (userInterfaceEntity)
            {
                drawUserInterfaceEntries();
                drawScriptingEntries();
                drawAudioEntries();
            }
            else
            {
                drawRenderingEntries();
                drawPhysicsEntries();
                drawAnimationEntries();
                drawTilemapEntries();
                drawScriptingEntries();
                drawAudioEntries();
            }
            return;
        }

        if (userInterfaceEntity)
        {
            if (ImGui::BeginMenu("User Interface"))
            {
                drawUserInterfaceEntries();
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Scripting"))
            {
                drawScriptingEntries();
                ImGui::EndMenu();
            }
            if (ImGui::BeginMenu("Audio"))
            {
                drawAudioEntries();
                ImGui::EndMenu();
            }
            return;
        }

        if (ImGui::BeginMenu("Rendering"))
        {
            drawRenderingEntries();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Physics 2D"))
        {
            drawPhysicsEntries();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Animation"))
        {
            drawAnimationEntries();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Tilemap"))
        {
            drawTilemapEntries();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Scripting"))
        {
            drawScriptingEntries();
            ImGui::EndMenu();
        }
        if (ImGui::BeginMenu("Audio"))
        {
            drawAudioEntries();
            ImGui::EndMenu();
        }
    }

    template<typename T>
    void SceneHierarchyPanel::DisplayAddComponentEntry(Entity entity, const std::string &entryName,
                                                       const std::string &searchFilter)
    {
        if (!ContainsCaseInsensitive(entryName, searchFilter)
            || std::all_of(m_InspectorTargets.begin(), m_InspectorTargets.end(),
                           [](Entity target) { return target.HasComponent<T>(); })
            || !ImGui::MenuItem(entryName.c_str()))
            return;

        auto group = CreateScope<EditorCommandGroup>();
        group->Description = "Add " + entryName;
        for (Entity target : m_InspectorTargets)
        {
            if (target.HasComponent<T>())
                continue;
            target.AddComponent<T>();
            if (m_CommandHistory)
                group->Add(ComponentPresenceCommand::Capture<T>(m_Context, target, true));
        }
        if (m_CommandHistory)
            m_CommandHistory->Execute(std::move(group));
        ImGui::CloseCurrentPopup();
    }

}
