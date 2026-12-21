#include "Hepch.h"
#include "UserInterfaceEditorPanel.h"
#include "EditorLayoutDefaults.h"
#include "ContentBrowserPanel.h"
#include "SceneHierarchyPanel.h"
#include "commands/EditorCommandHistory.h"
#include "Module/UserInterface/UserInterfaceAsset.h"
#include "Module/UserInterface/RectangleLayout.h"
#include "commands/EditorCommands.h"
#include "DesignerLayout.h"
#include "InspectorControls.h"
#include "Module/Render/RenderCore/Framebuffer.h"
#include <cmath>
#include <cfloat>
#include "Project/Project.h"
#include <imgui.h>
#include <imgui_internal.h>
#include <algorithm>
#include <unordered_set>

namespace Himii
{
    namespace
    {
        std::filesystem::path ResolveDocumentPath(AssetHandle handle)
        {
            auto manager = Project::TryGetAssetManager();
            if (!manager)
                return {};
            const auto& registry = manager->GetAssetRegistry();
            const auto found = registry.find(handle);
            if (found == registry.end() || found->second.Type != AssetType::UserInterface)
                return {};
            return Project::GetAssetFileSystemPath(found->second.FilePath);
        }
    }

    struct UserInterfaceEditorPanel::Document
    {
        Ref<UserInterfaceAsset> Asset;
        AssetHandle Handle;
        EditorCommandHistory History;
        SceneHierarchyPanel Hierarchy;
        std::string Identifier;
        std::string Status;
        bool FocusRequested = true;
        bool Dirty = false;
        bool Closing = false;
        bool Focused = false;
        bool ResetLayout = false;
        bool LayoutReady = false;

        Document(Ref<UserInterfaceAsset> asset, AssetHandle handle)
            : Asset(std::move(asset)), Handle(handle), Hierarchy(Asset->GetScene()),
              Identifier(std::to_string(static_cast<uint64_t>(handle)))
        {
            Hierarchy.SetCommandHistory(&History);
            Hierarchy.SetUserInterfaceRoot(Asset->GetRoot(), handle);
        }

        bool Save()
        {
            if (Drag.Mode != Operation::None)
                FinishInteraction(false);
            Hierarchy.FinishInspectorEdit();
            const auto path = ResolveDocumentPath(Handle);
            std::error_code error;
            for (auto entity : Asset->GetScene()->GetAllEntitiesWith<UserInterfaceWidgetComponent>())
            {
                const auto widget = Asset->GetScene()->Registry().get<UserInterfaceWidgetComponent>(entity).Widget;
                if (widget != 0 && !UserInterfaceAsset::CanEmbed(Handle, widget))
                {
                    Status = "Missing or cyclic Widget reference.";
                    Dirty = true;
                    return false;
                }
            }
            if (path.empty() || !std::filesystem::is_regular_file(path, error) || !Asset->Save(path))
            {
                Status = "Save failed. Check the file and Console.";
                Dirty = true;
                return false;
            }
            Project::GetAssetManager()->UnloadAsset(Handle);
            Status = "Saved";
            Dirty = false;
            return true;
        }

        using Rectangle = Scene::ResolvedRectTransform;
        enum class Operation { None, Pan, Move, Resize, Pivot, Rotate };

        struct Item
        {
            Entity Target;
            Rectangle Bounds;
            Rectangle Parent;
            Entity Reference;
        };

        struct Change
        {
            UUID Identifier;
            RectTransformComponent Before;
            Rectangle Parent;
            Rectangle Bounds;
        };

        struct Interaction
        {
            Operation Mode = Operation::None;
            glm::vec2 Start{0};
            glm::vec2 Direction{0};
            glm::vec2 InitialPan{0};
            std::vector<Change> Changes;
            std::vector<float> Targets[2];
            glm::bvec2 Snapped{false};
            glm::vec2 Line{0};
        };

        Interaction Drag;
        glm::vec2 Pan{0};
        glm::vec2 Center{0};
        float Zoom = 1.0f;
        float DisplayScale = 1.0f;
        bool Fit = true;
        bool ShowBounds = true;
        glm::ivec2 TargetSize{1920, 1080};
        bool UseReference = true;
        std::vector<Item> Items;

        static ImVec2 ScreenPoint(glm::vec2 value) { return {value.x, value.y}; }

        static glm::vec2 LocalPoint(const Rectangle& bounds, glm::vec2 world)
        {
            return glm::vec2(glm::inverse(bounds.WorldTransform) * glm::vec4(world, 0, 1));
        }

        static glm::vec2 LocalVector(const Rectangle& bounds, glm::vec2 offset)
        {
            return glm::vec2(glm::inverse(bounds.WorldTransform) * glm::vec4(offset, 0, 0));
        }

        glm::vec2 ToScreen(const Rectangle& bounds, glm::vec2 normalized) const
        {
            const glm::vec2 world(bounds.WorldTransform * glm::vec4(normalized * bounds.Size, 0, 1));
            return Center + world * glm::vec2(DisplayScale, -DisplayScale);
        }

        glm::vec2 ToWorld(glm::vec2 screen) const
        {
            return (screen - Center) / glm::vec2(DisplayScale, -DisplayScale);
        }

        const Item* FindItem(Entity entity) const
        {
            for (const auto& item : Items)
                if (!item.Reference && item.Target == entity)
                    return &item;
            return nullptr;
        }

        static glm::vec2 PositionInParent(const Change& change)
        {
            return LocalPoint(change.Parent, glm::vec2(change.Bounds.WorldTransform[3]));
        }

        // ResolveChildRectangle 的逆运算。改变锚点、尺寸或枢轴时可独立指定矩形中心。
        static void SetBounds(RectTransformComponent& value, glm::vec2 parent, glm::vec2 center, glm::vec2 size)
        {
            const auto span = value.AnchorMaximum - value.AnchorMinimum;
            value.SizeDelta = size - parent * span;
            value.AnchoredPosition = center - parent * (value.AnchorMinimum + span * value.Pivot - 0.5f)
                                     + (value.Pivot - 0.5f) * size;
        }

        static bool Changed(const RectTransformComponent& before, const RectTransformComponent& after)
        {
            return before.AnchorMinimum != after.AnchorMinimum || before.AnchorMaximum != after.AnchorMaximum
                || before.Pivot != after.Pivot || before.AnchoredPosition != after.AnchoredPosition
                || before.SizeDelta != after.SizeDelta || before.RotationRadians != after.RotationRadians;
        }

        bool HasChanges() const
        {
            if (Dirty || Hierarchy.HasPendingInspectorEdit())
                return true;
            for (const auto& change : Drag.Changes)
            {
                Entity entity = Asset->GetScene()->GetEntityByUUID(change.Identifier);
                if (entity && entity.HasComponent<RectTransformComponent>()
                    && Changed(change.Before, entity.GetComponent<RectTransformComponent>()))
                    return true;
            }
            return false;
        }

        void Capture(Entity entity)
        {
            const auto* item = FindItem(entity);
            if (item && item->Parent.Valid && !Asset->GetScene()->IsLayoutControlled(entity))
                Drag.Changes.push_back({entity.GetUUID(), entity.GetComponent<RectTransformComponent>(),
                                        item->Parent, item->Bounds});
        }

        void FinishInteraction(bool cancel)
        {
            auto& scene = Asset->GetScene();
            Scope<EditorCommandGroup> group;
            for (const auto& change : Drag.Changes)
            {
                Entity entity = scene->GetEntityByUUID(change.Identifier);
                if (!entity || !entity.HasComponent<RectTransformComponent>())
                    continue;
                auto& value = entity.GetComponent<RectTransformComponent>();
                if (!Changed(change.Before, value))
                    continue;
                if (cancel)
                {
                    value = change.Before;
                    scene->NotifyEntityLocalTransformChanged(entity);
                    continue;
                }
                if (!group)
                    group = CreateScope<EditorCommandGroup>();
                group->Add(CreateScope<ModifyRectTransformCommand>(scene, change.Identifier, change.Before, value));
            }
            if (group)
            {
                group->Description = "Edit UI Layout";
                History.Execute(std::move(group));
            }
            if (cancel && Drag.Mode == Operation::Pan)
                Pan = Drag.InitialPan;
            Drag = {};
        }

        struct Extent
        {
            glm::vec2 Minimum;
            glm::vec2 Maximum;

            float Point(int axis, int index) const
            {
                return glm::mix(Minimum[axis], Maximum[axis], 0.5f * index);
            }
        };

        static Extent Measure(const Rectangle& rectangle)
        {
            const auto& matrix = rectangle.WorldTransform;
            const auto radius = (glm::abs(glm::vec2(matrix[0])) * rectangle.Size.x
                               + glm::abs(glm::vec2(matrix[1])) * rectangle.Size.y) * 0.5f;
            return {glm::vec2(matrix[3]) - radius, glm::vec2(matrix[3]) + radius};
        }

        Extent SelectionExtent() const
        {
            auto result = Measure(Drag.Changes.front().Bounds);
            for (const auto& change : Drag.Changes)
            {
                const auto bounds = Measure(change.Bounds);
                result.Minimum = glm::min(result.Minimum, bounds.Minimum);
                result.Maximum = glm::max(result.Maximum, bounds.Maximum);
            }
            return result;
        }

        void Arrange(int axis, int point, bool useParent)
        {
            Hierarchy.FinishInspectorEdit();
            for (Entity target : Hierarchy.GetSelectedEntities(true))
                Capture(target);
            if (Drag.Changes.empty())
                return;
            const auto selection = SelectionExtent();
            float gap = 0;
            if (point < 0)
            {
                if (Drag.Changes.size() < 3)
                {
                    FinishInteraction(true);
                    return;
                }
                std::stable_sort(Drag.Changes.begin(), Drag.Changes.end(), [axis](const Change& left, const Change& right)
                {
                    return Measure(left.Bounds).Minimum[axis] < Measure(right.Bounds).Minimum[axis];
                });
                float remaining = selection.Maximum[axis] - selection.Minimum[axis];
                for (const auto& change : Drag.Changes)
                {
                    const auto bounds = Measure(change.Bounds);
                    remaining -= bounds.Maximum[axis] - bounds.Minimum[axis];
                }
                gap = remaining / static_cast<float>(Drag.Changes.size() - 1);
            }
            float cursor = selection.Minimum[axis];
            for (const auto& change : Drag.Changes)
            {
                const auto bounds = Measure(change.Bounds);
                const auto reference = useParent ? Measure(change.Parent) : selection;
                glm::vec2 offset(0);
                offset[axis] = point < 0 ? cursor - bounds.Minimum[axis]
                                         : reference.Point(axis, point) - bounds.Point(axis, point);
                cursor += bounds.Maximum[axis] - bounds.Minimum[axis] + gap;
                if (std::abs(offset[axis]) < 0.0001f)
                    continue;
                Entity target = Asset->GetScene()->GetEntityByUUID(change.Identifier);
                auto& value = target.GetComponent<RectTransformComponent>();
                value.AnchoredPosition += LocalVector(change.Parent, offset);
                value.WorldTransformDirty = true;
                Asset->GetScene()->NotifyEntityLocalTransformChanged(target);
            }
            FinishInteraction(false);
        }

        bool AlignToParent = false;
        bool SnapControls = true;
        bool SnapGrid = false;
        bool ShowGuides = true;
        int GridSize = 8;
        glm::vec2 CanvasSize{0};
        glm::vec2 GuidePosition{0};
        std::vector<float> Guides[2];

        void DrawAlignmentMenu(size_t count)
        {
            if (ImGui::Button("Align"))
                ImGui::OpenPopup("Alignment");
            if (!ImGui::BeginPopup("Alignment"))
                return;
            if (count > 1)
                ImGui::Checkbox("Relative to each parent", &AlignToParent);
            else
                ImGui::TextDisabled("Relative to parent");
            ImGui::Separator();
            const char* labels[] = {"Left", "Center horizontally", "Right", "Bottom", "Center vertically", "Top"};
            for (int index : {0, 1, 2, 5, 4, 3})
            {
                if (ImGui::MenuItem(labels[index]))
                    Arrange(index / 3, index % 3, count == 1 || AlignToParent);
                if (index == 2)
                    ImGui::Separator();
            }
            ImGui::Separator();
            if (ImGui::MenuItem("Distribute horizontal gaps", nullptr, false, count >= 3))
                Arrange(0, -1, false);
            if (ImGui::MenuItem("Distribute vertical gaps", nullptr, false, count >= 3))
                Arrange(1, -1, false);
            ImGui::EndPopup();
        }

        void DrawSnapMenu()
        {
            if (ImGui::Button("Snap"))
                ImGui::OpenPopup("Snapping");
            if (!ImGui::BeginPopup("Snapping"))
                return;
            ImGui::Checkbox("Canvas, parent and siblings", &SnapControls);
            ImGui::Checkbox("Grid", &SnapGrid);
            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
            ImGui::DragInt("Grid size", &GridSize, 1, 1, 1024, "%d", ImGuiSliderFlags_AlwaysClamp);
            GridSize = std::clamp(GridSize, 1, 1024);
            ImGui::Checkbox("Show and snap to guides", &ShowGuides);
            if (ImGui::Button("Clear guides"))
                for (auto& lines : Guides)
                    lines.clear();
            ImGui::TextDisabled("Right-click the canvas to edit guides.\nHold Ctrl while dragging to bypass snapping.");
            ImGui::EndPopup();
        }

        void PrepareSnapping()
        {
            const auto add = [&](const Rectangle& bounds)
            {
                const auto extent = Measure(bounds);
                for (int axis = 0; axis < 2; ++axis)
                    for (int point = 0; point < 3; ++point)
                        Drag.Targets[axis].push_back(extent.Point(axis, point));
            };
            if (Drag.Changes.empty() || !SnapControls)
                return;
            std::unordered_set<UUID> moving, parents;
            const auto& scene = Asset->GetScene();
            for (const auto& change : Drag.Changes)
            {
                moving.insert(change.Identifier);
                Entity parent = scene->GetParentEntity(scene->GetEntityByUUID(change.Identifier));
                if (parent && parents.insert(parent.GetUUID()).second)
                    add(change.Parent);
            }
            for (const auto& item : Items)
            {
                if (item.Reference || moving.count(item.Target.GetUUID()))
                    continue;
                Entity parent = scene->GetParentEntity(item.Target);
                if (!item.Parent.Valid || (parent && parents.count(parent.GetUUID())))
                    add(item.Bounds);
            }
        }

        float SnapDistance(int axis, const Extent& extent, float movement)
        {
            float nearest = 6.0f / DisplayScale;
            float correction = 0;
            const float origin = CanvasSize[axis] * (axis ? 0.5f : -0.5f);
            for (int point = 0; point < 3; ++point)
            {
                const float position = extent.Point(axis, point) + movement;
                const auto consider = [&](float target)
                {
                    const float distance = std::abs(target - position);
                    if (distance >= nearest)
                        return;
                    nearest = distance;
                    correction = target - position;
                    Drag.Snapped[axis] = true;
                    Drag.Line[axis] = target;
                };
                if (ShowGuides)
                    for (float guide : Guides[axis])
                        consider(origin + (axis ? -guide : guide));
                for (float target : Drag.Targets[axis])
                    consider(target);
                if (SnapGrid && point == (axis ? 2 : 0))
                    consider(origin + std::round((position - origin) / GridSize) * GridSize);
            }
            return correction;
        }

        glm::vec2 AdjustMovement(glm::vec2 delta)
        {
            Drag.Snapped = glm::bvec2(false);
            const auto& input = ImGui::GetIO();
            if (Drag.Changes.empty() || glm::length(delta) < 0.0001f)
                return delta;
            if (Drag.Mode == Operation::Move)
            {
                const auto extent = SelectionExtent();
                const int locked = input.KeyShift ? (std::abs(delta.x) > std::abs(delta.y) ? 1 : 0) : -1;
                for (int axis = 0; axis < 2; ++axis)
                {
                    if (axis == locked)
                        delta[axis] = 0;
                    else if (!input.KeyCtrl)
                        delta[axis] += SnapDistance(axis, extent, delta[axis]);
                }
            }
            else if (Drag.Mode == Operation::Resize && !input.KeyCtrl && !input.KeyShift)
            {
                const auto& bounds = Drag.Changes.front().Bounds;
                const auto& matrix = bounds.WorldTransform;
                const glm::vec2 handle(matrix * glm::vec4(Drag.Direction * bounds.Size * 0.5f, 0, 1));
                const glm::vec2 direction(matrix * glm::vec4(Drag.Direction, 0, 0));
                if (Drag.Direction.x != 0 && Drag.Direction.y != 0)
                {
                    for (int axis = 0; axis < 2; ++axis)
                        delta[axis] += SnapDistance(axis, {handle, handle}, delta[axis]);
                }
                else
                {
                    // 边手柄沿局部轴移动，吸附修正也必须沿该轴投影。
                    const int axis = std::abs(direction.x) >= std::abs(direction.y) ? 0 : 1;
                    delta = direction * glm::dot(delta, direction);
                    delta += direction * (SnapDistance(axis, {handle, handle}, delta[axis]) / direction[axis]);
                }
                const auto next = bounds.Size + LocalVector(bounds, delta) * Drag.Direction * (input.KeyAlt ? 2.0f : 1.0f);
                if (next.x < 1 || next.y < 1)
                    Drag.Snapped = glm::bvec2(false);
            }
            return delta;
        }

        void DrawGuides(glm::vec2 origin, glm::vec2 available, glm::vec2 mouse, bool hovered)
        {
            const auto scale = glm::vec2(DisplayScale, -DisplayScale);
            const auto corner = Center - CanvasSize * DisplayScale * 0.5f;
            if (hovered && Drag.Mode == Operation::None && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            {
                GuidePosition = glm::round((mouse - corner) / DisplayScale);
                ImGui::OpenPopup("Canvas guides");
            }
            if (ImGui::BeginPopup("Canvas guides"))
            {
                ImGui::TextDisabled("Distance from top left");
                for (int axis = 0; axis < 2; ++axis)
                {
                    ImGui::PushID(axis);
                    ImGui::SetNextItemWidth(ImGui::GetFontSize() * 7);
                    ImGui::InputFloat("##Distance", &GuidePosition[axis], 0, 0, "%.1f");
                    ImGui::SameLine();
                    auto& lines = Guides[axis];
                    const auto found = std::find_if(lines.begin(), lines.end(), [&](float position)
                    {
                        return std::abs(position - GuidePosition[axis]) < 0.01f;
                    });
                    if (ImGui::Button(axis ? "Add horizontal" : "Add vertical") && found == lines.end())
                    {
                        lines.push_back(GuidePosition[axis]);
                        ShowGuides = true;
                        ImGui::CloseCurrentPopup();
                    }
                    ImGui::PopID();
                }
                if (ImGui::BeginMenu("Edit guides", !Guides[0].empty() || !Guides[1].empty()))
                {
                    for (int axis = 0; axis < 2; ++axis)
                    {
                        ImGui::PushID(axis);
                        auto& lines = Guides[axis];
                        for (size_t index = 0; index < lines.size(); ++index)
                        {
                            ImGui::PushID(static_cast<int>(index));
                            ImGui::SetNextItemWidth(ImGui::GetFontSize() * 8);
                            ImGui::DragFloat(axis ? "Y" : "X", &lines[index], 1, 0, 0, "%.1f");
                            ImGui::SameLine();
                            const bool remove = ImGui::SmallButton("Remove");
                            ImGui::PopID();
                            if (remove)
                            {
                                lines.erase(lines.begin() + index);
                                break;
                            }
                        }
                        ImGui::PopID();
                    }
                    ImGui::EndMenu();
                }
                ImGui::EndPopup();
            }

            auto* drawing = ImGui::GetWindowDrawList();
            const auto line = [&](int axis, float coordinate, ImU32 color)
            {
                auto first = origin, last = origin + available;
                first[axis] = last[axis] = coordinate;
                drawing->AddLine(ScreenPoint(first), ScreenPoint(last), color);
            };
            const auto end = corner + CanvasSize * DisplayScale;
            const float step = GridSize * DisplayScale;
            if (SnapGrid && step >= 8.0f)
            {
                drawing->PushClipRect(ScreenPoint(corner), ScreenPoint(end), true);
                for (int axis = 0; axis < 2; ++axis)
                {
                    const float start = std::max(0.0f, std::ceil((origin[axis] - corner[axis]) / step));
                    const float limit = std::min(end[axis], origin[axis] + available[axis]);
                    for (float position = corner[axis] + start * step; position < limit; position += step)
                        line(axis, position, ImGui::GetColorU32(ImGuiCol_Text, 0.12f));
                }
                drawing->PopClipRect();
            }
            for (int axis = 0; axis < 2; ++axis)
            {
                if (ShowGuides)
                    for (float guide : Guides[axis])
                        line(axis, corner[axis] + guide * DisplayScale, IM_COL32(83, 203, 230, 190));
                if (Drag.Snapped[axis])
                    line(axis, Center[axis] + Drag.Line[axis] * scale[axis], IM_COL32(245, 139, 205, 245));
            }
        }

        void UpdateInteraction(glm::vec2 mouse)
        {
            if (Drag.Mode == Operation::Pan)
            {
                Pan = Drag.InitialPan + mouse - Drag.Start;
                return;
            }
            const auto& input = ImGui::GetIO();
            const auto delta = AdjustMovement(ToWorld(mouse) - ToWorld(Drag.Start));
            for (const auto& change : Drag.Changes)
            {
                Entity entity = Asset->GetScene()->GetEntityByUUID(change.Identifier);
                if (!entity || !entity.HasComponent<RectTransformComponent>())
                    continue;
                auto& value = entity.GetComponent<RectTransformComponent>();
                value = change.Before;
                if (glm::length(delta) < 0.0001f)
                {
                    Asset->GetScene()->NotifyEntityLocalTransformChanged(entity);
                    continue;
                }
                const auto local = LocalVector(change.Bounds, delta);
                const auto parentSize = change.Parent.Size;
                const auto size = change.Bounds.Size;
                const auto position = PositionInParent(change);
                if (Drag.Mode == Operation::Move)
                {
                    value.AnchoredPosition += LocalVector(change.Parent, delta);
                }
                else if (Drag.Mode == Operation::Pivot)
                {
                    value.Pivot = glm::clamp(value.Pivot + local / size, glm::vec2(0), glm::vec2(1));
                    SetBounds(value, parentSize, position, size);
                }
                else if (Drag.Mode == Operation::Rotate)
                {
                    const auto pivot = (value.Pivot - 0.5f) * size;
                    const auto from = LocalPoint(change.Bounds, ToWorld(Drag.Start)) - pivot;
                    const auto to = LocalPoint(change.Bounds, ToWorld(mouse)) - pivot;
                    value.RotationRadians += std::atan2(from.x * to.y - from.y * to.x, glm::dot(from, to));
                    const float step = glm::radians(15.0f);
                    if (input.KeyShift)
                        value.RotationRadians = std::round(value.RotationRadians / step) * step;
                    const auto rotated = [&](float angle)
                    {
                        return glm::vec2(std::cos(angle) * pivot.x - std::sin(angle) * pivot.y,
                                         std::sin(angle) * pivot.x + std::cos(angle) * pivot.y);
                    };
                    value.AnchoredPosition += rotated(change.Before.RotationRadians) - rotated(value.RotationRadians);
                }
                else if (Drag.Mode == Operation::Resize)
                {
                    const auto direction = Drag.Direction;
                    auto next = glm::max(size + local * direction * (input.KeyAlt ? 2.0f : 1.0f), glm::vec2(1));
                    if (input.KeyShift)
                    {
                        const auto ratios = next / size;
                        const float ratio = std::abs(ratios.x - 1) > std::abs(ratios.y - 1) ? ratios.x : ratios.y;
                        next = size * std::max(ratio, 1.0f / std::min(size.x, size.y));
                    }
                    const auto shift = input.KeyAlt ? glm::vec2(0) : (next - size) * direction * 0.5f;
                    const glm::vec2 worldShift(change.Bounds.WorldTransform * glm::vec4(shift, 0, 0));
                    SetBounds(value, parentSize, position + LocalVector(change.Parent, worldShift), next);
                }
                value.WorldTransformDirty = true;
                Asset->GetScene()->NotifyEntityLocalTransformChanged(entity);
            }
        }

        Ref<Framebuffer> Preview;
        bool PivotTool = false;
        bool CustomSize = false;
        bool FocusSelection = false;
        bool PanWithSpace = false;
        bool CanvasVisible = false;

        void BuildLayout(Entity root, const Rectangle& frame)
        {
            Items.clear();
            std::unordered_set<UUID> expanding{Handle};
            root.GetComponent<RectTransformComponent>().ResolvedSize = frame.Size;
            const auto visit = [&](auto&& recurse, const Ref<Scene>& source, Entity entity,
                                   const Rectangle& bounds, const Rectangle& parent, Entity reference) -> void
            {
                if (Items.size() >= 65536)
                    return;
                Items.push_back({entity, bounds, parent, reference});
                const auto content = entity.HasComponent<UIScrollViewComponent>()
                    ? ResolveScrollContent(bounds, entity.GetComponent<UIScrollViewComponent>()) : bounds;
                if (entity.HasComponent<UserInterfaceWidgetComponent>())
                {
                    const auto handle = entity.GetComponent<UserInterfaceWidgetComponent>().Widget;
                    if (handle != 0 && expanding.size() < 64 && expanding.insert(handle).second)
                    {
                        auto asset = std::dynamic_pointer_cast<UserInterfaceAsset>(Project::GetAssetManager()->GetAsset(handle));
                        if (asset && asset->GetKind() == UserInterfaceKind::Widget)
                        {
                            Entity nested = asset->GetScene()->GetEntityByUUID(asset->GetRoot());
                            auto transform = nested.GetComponent<RectTransformComponent>();
                            transform.AnchorMinimum = glm::vec2(0);
                            transform.AnchorMaximum = glm::vec2(1);
                            transform.SizeDelta = transform.AnchoredPosition = glm::vec2(0);
                            recurse(recurse, asset->GetScene(), nested, ResolveChildRectangle(transform, content),
                                    content, reference ? reference : entity);
                        }
                        expanding.erase(handle);
                    }
                }
                for (const auto& child : source->ResolveLayoutChildren(entity, bounds))
                    recurse(recurse, source, source->GetEntityByUUID(child.Identifier), child.Bounds, content, reference);
            };
            visit(visit, Asset->GetScene(), root, frame, {}, {});
        }

        void DrawToolbar(Entity root, glm::ivec2 reference)
        {
            const auto& style = ImGui::GetStyle();
            const auto follow = [&](float width)
            {
                if (ImGui::GetContentRegionAvail().x + ImGui::GetCursorScreenPos().x
                    - ImGui::GetItemRectMax().x > width + style.ItemSpacing.x)
                    ImGui::SameLine();
            };
            const float unit = ImGui::GetFontSize();
            if (UseReference)
                TargetSize = reference;
            const auto label = std::to_string(TargetSize.x) + " x " + std::to_string(TargetSize.y);
            ImGui::SetNextItemWidth(9.5f * unit);
            if (ImGui::BeginCombo("##Resolution", label.c_str()))
            {
                if (ImGui::Selectable(root.HasComponent<CanvasComponent>() ? "Reference Resolution" : "Widget Size", UseReference))
                {
                    UseReference = true;
                    CustomSize = false;
                    TargetSize = reference;
                    Fit = true;
                }
                for (const auto& preset : DesignerLayout::Presets)
                {
                    const glm::ivec2 size(preset.Width, preset.Height);
                    if (ImGui::Selectable(preset.Label, !UseReference && !CustomSize && TargetSize == size))
                    {
                        TargetSize = size;
                        UseReference = CustomSize = false;
                        Fit = true;
                    }
                }
                if (ImGui::Selectable("Custom...", CustomSize))
                {
                    UseReference = false;
                    CustomSize = true;
                }
                ImGui::EndCombo();
            }
            DrawInspectorTooltipIfHovered("Preview size only. Canvas reference resolution stays unchanged.");
            follow(unit * 3);
            if (ImGui::Button("Swap"))
            {
                std::swap(TargetSize.x, TargetSize.y);
                UseReference = false;
                Fit = true;
            }
            DrawInspectorTooltipIfHovered("Swap width and height");
            follow(unit * 2.6f);
            if (DrawEditorToggleButton("Fit", Fit, "Fit canvas (Home)"))
                Fit = true;
            follow(unit * 3.5f);
            if (ImGui::Button("100%"))
            {
                Fit = false;
                Pan = {};
                Zoom = 1;
            }
            follow(unit * 3.5f);
            if (DrawEditorToggleButton("Rect", !PivotTool, "Move, resize and rotate"))
            {
                PivotTool = false;
            }
            follow(unit * 3.5f);
            if (DrawEditorToggleButton("Pivot", PivotTool, "Drag the pivot without moving the rectangle"))
            {
                PivotTool = true;
            }
            follow(unit * 4.5f);
            if (DrawEditorToggleButton("Bounds", ShowBounds, "Show all control outlines"))
                ShowBounds = !ShowBounds;
            follow(unit * 5.0f);
            auto selected = Hierarchy.GetSelectedEntity();
            const auto selection = Hierarchy.GetSelectedEntities(true);
            const bool editable = !selection.empty() && std::all_of(selection.begin(), selection.end(), [&](Entity target)
            {
                return target != root && !Asset->GetScene()->IsLayoutControlled(target) && FindItem(target);
            });
            ImGui::BeginDisabled(!editable);
            DrawAlignmentMenu(selection.size());
            follow(unit * 5.0f);
            auto minimum = selected ? selected.GetComponent<RectTransformComponent>().AnchorMinimum : glm::vec2(0);
            auto maximum = selected ? selected.GetComponent<RectTransformComponent>().AnchorMaximum : glm::vec2(0);
            bool alignPivot = false, snap = false;
            if (DrawAnchorPresetPicker(minimum, maximum, alignPivot, snap))
            {
                Hierarchy.FinishInspectorEdit();
                for (Entity entity : Hierarchy.GetSelectedEntities(true))
                    Capture(entity);
                for (const auto& change : Drag.Changes)
                {
                    auto entity = Asset->GetScene()->GetEntityByUUID(change.Identifier);
                    DesignerLayout::ApplyAnchors(entity.GetComponent<RectTransformComponent>(), change.Parent.Size,
                                                 minimum, maximum, alignPivot, snap);
                }
                FinishInteraction(false);
            }
            ImGui::EndDisabled();
            follow(unit * 4.5f);
            DrawSnapMenu();
            if (CustomSize)
            {
                ImGui::SetNextItemWidth(unit * 11);
                if (ImGui::InputInt2("Preview Size", &TargetSize.x))
                {
                    TargetSize = glm::clamp(TargetSize, glm::ivec2(1), glm::ivec2(16384));
                    Fit = true;
                }
            }
        }

        void DrawPreview(glm::vec2 origin, glm::vec2 available, const Rectangle& frame)
        {
            const auto& input = ImGui::GetIO();
            const glm::vec2 density(input.DisplayFramebufferScale.x, input.DisplayFramebufferScale.y);
            // 离屏纹理只分配可见工作区大小，放大或预览超宽屏时不会分配整张目标纹理。
            const glm::uvec2 pixels(glm::clamp(glm::ceil(available * density), glm::vec2(1), glm::vec2(4096)));
            if (!Preview)
            {
                FramebufferSpecification specification;
                specification.Width = pixels.x;
                specification.Height = pixels.y;
                specification.Attachments = {FramebufferFormat::RGBA8};
                Preview = Framebuffer::Create(specification);
            }
            else if (Preview->GetSpecification().Width != pixels.x || Preview->GetSpecification().Height != pixels.y)
                Preview->Resize(pixels.x, pixels.y);

            std::vector<Scene::UserInterfacePreviewItem> content;
            content.reserve(Items.size());
            for (const auto& item : Items)
                if (item.Parent.Valid || !item.Target.HasComponent<CanvasComponent>())
                    content.push_back({item.Target, item.Bounds});
            const auto background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
            const auto offset = Center - origin;
            Preview->BindCapturingPrevious();
            Scene::RenderUserInterfacePreview(content, available, {offset.x, available.y - offset.y}, DisplayScale, glm::vec2(pixels) / available,
                                              {background.x, background.y, background.z, 1.0f});
            Preview->UnbindRestoringPrevious();
            auto* drawing = ImGui::GetWindowDrawList();
            const auto half = frame.Size * DisplayScale * 0.5f;
            drawing->PushClipRect(ScreenPoint(Center - half), ScreenPoint(Center + half), true);
            drawing->AddImage((ImTextureID)(intptr_t)Preview->GetColorAttachmentRendererID(),
                              ScreenPoint(origin), ScreenPoint(origin + available), {0, 1}, {1, 0});
            drawing->PopClipRect();
            drawing->AddRect(ScreenPoint(Center - half), ScreenPoint(Center + half),
                             ImGui::GetColorU32(ImGuiCol_TextDisabled));
        }

        void DrawRectangle(const Item& item, ImU32 color, float thickness)
        {
            auto* drawing = ImGui::GetWindowDrawList();
            const auto& bounds = item.Bounds;
            if (bounds.Clipped)
            {
                const auto clip = bounds.Clip;
                const auto minimum = Center + glm::vec2(clip.x, -clip.w) * DisplayScale;
                const auto maximum = Center + glm::vec2(clip.z, -clip.y) * DisplayScale;
                drawing->PushClipRect(ScreenPoint(minimum), ScreenPoint(maximum), true);
            }
            drawing->AddQuad(ScreenPoint(ToScreen(bounds, {-0.5f, 0.5f})), ScreenPoint(ToScreen(bounds, {0.5f, 0.5f})),
                             ScreenPoint(ToScreen(bounds, {0.5f, -0.5f})), ScreenPoint(ToScreen(bounds, {-0.5f, -0.5f})),
                             color, thickness);
            if (bounds.Clipped)
                drawing->PopClipRect();
        }

        void DrawHandles(const Item& item, glm::vec2 mouse, bool hovered, bool pressed)
        {
            const auto& bounds = item.Bounds;
            const auto& value = item.Target.GetComponent<RectTransformComponent>();
            const auto accent = ImGui::GetColorU32(ImGuiCol_CheckMark);
            const float radius = std::max(3.0f, ImGui::GetFontSize() * 0.24f);
            auto* drawing = ImGui::GetWindowDrawList();
            DrawRectangle(item, accent, 2);
            if (!item.Parent.Valid || Asset->GetScene()->IsLayoutControlled(item.Target))
                return;

            const auto anchor = [&](float x, float y)
            {
                const auto point = ToScreen(item.Parent, glm::vec2(x, y) - 0.5f);
                drawing->AddCircle(ScreenPoint(point), radius + 1, ImGui::GetColorU32(ImGuiCol_TextDisabled), 12, 1.5f);
            };
            anchor(value.AnchorMinimum.x, value.AnchorMinimum.y);
            anchor(value.AnchorMinimum.x, value.AnchorMaximum.y);
            anchor(value.AnchorMaximum.x, value.AnchorMinimum.y);
            anchor(value.AnchorMaximum.x, value.AnchorMaximum.y);

            Operation hot = Operation::None;
            glm::vec2 direction{0};
            float nearest = radius + 3;
            const auto handle = [&](glm::vec2 position, Operation mode, glm::vec2 axis)
            {
                const auto distance = glm::length(mouse - position);
                const bool over = hovered && distance < nearest;
                if (over)
                {
                    nearest = distance;
                    hot = mode;
                    direction = axis;
                }
                const auto fill = ImGui::GetColorU32(over ? ImGuiCol_CheckMark : ImGuiCol_Text);
                if (mode == Operation::Resize)
                {
                    drawing->AddRectFilled(ScreenPoint(position - radius), ScreenPoint(position + radius), fill, 1);
                    drawing->AddRect(ScreenPoint(position - radius), ScreenPoint(position + radius), accent, 1);
                }
                else
                {
                    drawing->AddCircleFilled(ScreenPoint(position), radius + 1, fill);
                    drawing->AddCircle(ScreenPoint(position), radius + 1, accent, 16, 1.5f);
                }
            };

            if (PivotTool)
                handle(ToScreen(bounds, value.Pivot - 0.5f), Operation::Pivot, {});
            else
            {
                const auto top = ToScreen(bounds, {0, 0.5f});
                const auto rotation = top + glm::normalize(top - ToScreen(bounds, {})) * radius * 6.0f;
                drawing->AddLine(ScreenPoint(top), ScreenPoint(rotation), accent);
                handle(rotation, Operation::Rotate, {});
                for (int row = -1; row <= 1; ++row)
                    for (int column = -1; column <= 1; ++column)
                    {
                        if (!row && !column)
                            continue;
                        const glm::vec2 axis(column, row);
                        handle(ToScreen(bounds, axis * 0.5f), Operation::Resize, axis);
                    }
            }
            if (hot != Operation::None && Drag.Mode == Operation::None)
            {
                ImGuiMouseCursor cursor = ImGuiMouseCursor_Hand;
                if (hot == Operation::Resize)
                {
                    const auto axis = ToScreen(bounds, direction) - ToScreen(bounds, {});
                    const int orientation = static_cast<int>(std::round(std::atan2(axis.y, axis.x) / glm::radians(45.0f)));
                    constexpr ImGuiMouseCursor cursors[] = {ImGuiMouseCursor_ResizeEW, ImGuiMouseCursor_ResizeNWSE,
                                                            ImGuiMouseCursor_ResizeNS, ImGuiMouseCursor_ResizeNESW};
                    cursor = cursors[(orientation + 4) % 4];
                }
                ImGui::SetMouseCursor(cursor);
                if (pressed)
                {
                    Hierarchy.FinishInspectorEdit();
                    Drag.Mode = hot;
                    Drag.Start = mouse;
                    Drag.Direction = direction;
                    Capture(item.Target);
                    if (hot == Operation::Resize)
                        PrepareSnapping();
                }
            }
        }

        void SelectOrMove(glm::vec2 mouse)
        {
            Entity hit;
            for (auto iterator = Items.rbegin(); iterator != Items.rend(); ++iterator)
            {
                const auto world = ToWorld(mouse);
                const auto clip = iterator->Bounds.Clip;
                if (iterator->Bounds.Clipped && (world.x < clip.x || world.y < clip.y || world.x > clip.z || world.y > clip.w))
                    continue;
                const auto local = LocalPoint(iterator->Bounds, world);
                if (glm::all(glm::lessThanEqual(glm::abs(local), iterator->Bounds.Size * 0.5f)))
                {
                    hit = iterator->Reference ? iterator->Reference : iterator->Target;
                    break;
                }
            }
            auto selection = Hierarchy.GetSelectedEntities();
            const auto found = std::find(selection.begin(), selection.end(), hit);
            if (ImGui::GetIO().KeyCtrl)
            {
                if (found != selection.end())
                    selection.erase(found);
                else if (hit)
                    selection.push_back(hit);
                Hierarchy.SetSelectedEntities(selection);
                return;
            }
            if (!hit || found == selection.end())
                Hierarchy.SetSelectedEntity(hit);
            if (!hit || hit.GetUUID() == Asset->GetRoot() || Asset->GetScene()->IsLayoutControlled(hit))
                return;
            Hierarchy.FinishInspectorEdit();
            const auto roots = Hierarchy.GetSelectedEntities(true);
            for (Entity entity : roots)
                if (Asset->GetScene()->IsLayoutControlled(entity))
                    return;
            for (Entity entity : roots)
                Capture(entity);
            if (!Drag.Changes.empty())
            {
                PrepareSnapping();
                Drag.Mode = Operation::Move;
                Drag.Start = mouse;
            }
        }

        void DrawDesign()
        {
            const auto& scene = Asset->GetScene();
            Entity root = scene->GetEntityByUUID(Asset->GetRoot());
            if (!root)
                return;
            const bool screen = root.HasComponent<CanvasComponent>();
            const auto reference = screen ? root.GetComponent<CanvasComponent>().ReferenceResolution
                                          : root.GetComponent<RectTransformComponent>().SizeDelta;
            DrawToolbar(root, glm::ivec2(glm::clamp(glm::round(reference), glm::vec2(1), glm::vec2(16384))));
            const auto layout = screen ? scene->GetCanvasLayoutContext(TargetSize.x, TargetSize.y)
                                       : Scene::CanvasLayoutContext{true, TargetSize, TargetSize, 1.0f};
            Rectangle frame;
            frame.Valid = true;
            frame.Size = layout.LogicalSize;
            CanvasSize = frame.Size;
            const auto space = ImGui::GetContentRegionAvail();
            const glm::vec2 available(space.x, space.y - ImGui::GetTextLineHeightWithSpacing());
            if (!layout.Valid || available.x < 16 || available.y < 16)
                return;

            CanvasVisible = true;
            const auto start = ImGui::GetCursorScreenPos();
            const glm::vec2 origin(start.x, start.y);
            const auto middle = origin + available * 0.5f;
            const auto& input = ImGui::GetIO();
            const glm::vec2 mouse(input.MousePos.x, input.MousePos.y);
            ImGui::InvisibleButton("##Design", ScreenPoint(available),
                                   ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
            const bool hovered = ImGui::IsItemHovered();
            const bool pressed = hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left);
            if (ImGui::BeginDragDropTarget())
            {
                Hierarchy.AcceptUserInterfaceDrop();
                ImGui::EndDragDropTarget();
            }

            const bool shortcuts = !input.WantTextInput && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup)
                                   && (hovered || ImGui::IsWindowFocused());
            if (shortcuts && Drag.Mode == Operation::None)
            {
                if (ImGui::IsKeyPressed(ImGuiKey_Home, false))
                    Fit = true;
                if (!input.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_F, false))
                    FocusSelection = true;
            }
            if (Fit)
            {
                Zoom = 0.9f * std::min(available.x / TargetSize.x, available.y / TargetSize.y);
                Pan = {};
            }
            if (hovered && Drag.Mode == Operation::None && input.MouseWheel != 0)
            {
                const float next = std::clamp(Zoom * std::pow(1.15f, input.MouseWheel), 0.001f, 64.0f);
                const auto anchor = mouse - middle;
                Pan = anchor - (anchor - Pan) * (next / Zoom);
                Zoom = next;
                Fit = false;
            }
            if (hovered && Drag.Mode == Operation::None && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle)
                || (pressed && ImGui::IsKeyDown(ImGuiKey_Space))))
            {
                Fit = false;
                Drag.Mode = Operation::Pan;
                PanWithSpace = pressed;
                Drag.Start = mouse;
                Drag.InitialPan = Pan;
            }

            Center = middle + Pan;
            DisplayScale = Zoom * layout.ScaleFactor;
            if (Drag.Mode != Operation::None)
            {
                const auto button = Drag.Mode == Operation::Pan && !PanWithSpace
                                  ? ImGuiMouseButton_Middle : ImGuiMouseButton_Left;
                if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                    FinishInteraction(true);
                else
                {
                    if (Drag.Mode == Operation::Pan || ImGui::IsMouseDragging(button, 1.0f)
                        || (ImGui::IsMouseReleased(button) && input.MouseDragMaxDistanceSqr[button] >= 1.0f))
                        UpdateInteraction(mouse);
                    if (!ImGui::IsMouseDown(button))
                        FinishInteraction(false);
                }
                Center = middle + Pan;
            }

            BuildLayout(root, frame);
            const auto selected = Hierarchy.GetSelectedEntity();
            const auto* current = FindItem(selected);
            if (FocusSelection && current)
            {
                const auto& bounds = current->Bounds;
                const auto& matrix = bounds.WorldTransform;
                const auto extent = glm::abs(glm::vec2(matrix[0])) * bounds.Size.x
                                  + glm::abs(glm::vec2(matrix[1])) * bounds.Size.y;
                Zoom = std::clamp(0.75f * std::min(available.x / extent.x, available.y / extent.y)
                                  / layout.ScaleFactor, 0.001f, 64.0f);
                Fit = false;
                DisplayScale = Zoom * layout.ScaleFactor;
                Pan = glm::vec2(matrix[3]) * glm::vec2(-DisplayScale, DisplayScale);
                Center = middle + Pan;
            }
            FocusSelection = false;

            auto* drawing = ImGui::GetWindowDrawList();
            drawing->PushClipRect(start, ScreenPoint(origin + available), true);
            drawing->AddRectFilled(start, ScreenPoint(origin + available), ImGui::GetColorU32(ImGuiCol_FrameBg));
            DrawPreview(origin, available, frame);
            DrawGuides(origin, available, mouse, hovered);
            if (ShowBounds)
                for (const auto& item : Items)
                    if (!item.Reference && item.Parent.Valid)
                        DrawRectangle(item, ImGui::GetColorU32(ImGuiCol_Text, 0.32f), 1);
            for (Entity entity : Hierarchy.GetSelectedEntities())
                if (const auto* item = FindItem(entity); item && entity != selected)
                    DrawRectangle(*item, ImGui::GetColorU32(ImGuiCol_CheckMark, 0.7f), 1.5f);
            if (current)
            {
                const auto& bounds = current->Bounds;
                if (bounds.Clipped)
                {
                    const auto clip = bounds.Clip;
                    const auto minimum = Center + glm::vec2(clip.x, -clip.w) * DisplayScale;
                    const auto maximum = Center + glm::vec2(clip.z, -clip.y) * DisplayScale;
                    drawing->PushClipRect(ScreenPoint(minimum), ScreenPoint(maximum), true);
                    const bool inside = mouse.x >= minimum.x && mouse.x < maximum.x
                                     && mouse.y >= minimum.y && mouse.y < maximum.y;
                    DrawHandles(*current, mouse, hovered && inside, pressed && inside);
                    drawing->PopClipRect();
                }
                else
                    DrawHandles(*current, mouse, hovered, pressed);
                if (Drag.Mode == Operation::Resize)
                    ImGui::SetTooltip("%.1f x %.1f", current->Bounds.Size.x, current->Bounds.Size.y);
                else if (Drag.Mode == Operation::Rotate)
                    ImGui::SetTooltip("%.1f deg", glm::degrees(selected.GetComponent<RectTransformComponent>().RotationRadians));
                else if (Drag.Mode == Operation::Move)
                {
                    const auto position = selected.GetComponent<RectTransformComponent>().AnchoredPosition;
                    ImGui::SetTooltip("X %.1f    Y %.1f", position.x, position.y);
                }
                else if (Drag.Mode == Operation::Pivot)
                {
                    const auto pivot = selected.GetComponent<RectTransformComponent>().Pivot;
                    ImGui::SetTooltip("Pivot %.2f, %.2f", pivot.x, pivot.y);
                }
            }
            if (pressed && Drag.Mode == Operation::None)
                SelectOrMove(mouse);
            if (Drag.Mode == Operation::Pan || Drag.Mode == Operation::Move)
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            drawing->PopClipRect();
            ImGui::TextDisabled("Zoom %.1f%%    Scale %.3f    Layout %.1f x %.1f",
                                Zoom * 100, layout.ScaleFactor, frame.Size.x, frame.Size.y);
            DrawInspectorTooltipIfHovered("Wheel: Zoom   Middle or Space + drag: Pan   F: Focus   Home: Fit\n"
                "Right-click: Guides   Ctrl: Multi-select or bypass snap during drag   Shift: Constrain   Alt: Resize from center   Esc: Cancel");
        }

        static float WorkspaceWidth()
        {
            return 3.0f * EditorLayoutDefaults::MinimumInspectorWidth + 2.0f * ImGui::GetStyle().DockingSeparatorSize;
        }

        void DrawWorkspace(ImGuiID dock, ContentBrowserPanel& browser)
        {
            LayoutReady = true;
            const std::string hierarchy = "Hierarchy###Hierarchy" + Identifier;
            const std::string design = "Designer###Designer" + Identifier;
            const std::string details = "Details###Details" + Identifier;
            const auto available = ImGui::GetContentRegionAvail();
            const ImVec2 workspaceSize(std::max(available.x, WorkspaceWidth()), std::max(1.0f, available.y));
            // 分隔条限制在 DockSpace 内计算，停靠完成后恢复外层窗口样式。
            ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize,
                                ImVec2(EditorLayoutDefaults::MinimumInspectorWidth, ImGui::GetStyle().WindowMinSize.y));
            if (ResetLayout || !ImGui::DockBuilderGetNode(dock))
            {
                ResetLayout = false;
                ImGui::DockBuilderRemoveNode(dock);
                ImGui::DockBuilderAddNode(dock, ImGuiDockNodeFlags_DockSpace);
                ImGui::DockBuilderSetNodeSize(dock, workspaceSize);
                ImGuiID middle = dock;
                const auto left = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Left, 0.22f, nullptr, &middle);
                const auto right = ImGui::DockBuilderSplitNode(middle, ImGuiDir_Right, 0.36f, nullptr, &middle);
                if (auto* node = ImGui::DockBuilderGetNode(right))
                    node->SizeRef.x = std::max(node->SizeRef.x, EditorLayoutDefaults::MinimumInspectorWidth);
                ImGui::DockBuilderDockWindow(hierarchy.c_str(), left);
                ImGui::DockBuilderDockWindow(details.c_str(), right);
                ImGui::DockBuilderDockWindow(design.c_str(), middle);
                ImGui::DockBuilderFinish(dock);
            }
            // 恢复布局时 ImGui 直接读取侧栏的 SizeRef，不经过分隔条的拖动限制。
            if (auto* window = ImGui::FindWindowByName(details.c_str()); window && window->DockId)
            {
                auto* node = ImGui::DockBuilderGetNode(window->DockId);
                while (node && node->ParentNode && node->ParentNode->SplitAxis == ImGuiAxis_Y)
                    node = node->ParentNode;
                if (node && node->ParentNode && !node->HasCentralNodeChild)
                    node->SizeRef.x = std::max(node->SizeRef.x, EditorLayoutDefaults::MinimumInspectorWidth);
            }
            ImGuiWindowClass workspace;
            workspace.ClassId = dock;
            workspace.DockingAllowUnclassed = false;
            ImGui::DockSpace(dock, workspaceSize, ImGuiDockNodeFlags_None, &workspace);
            ImGui::PopStyleVar();
            const auto panel = [&](const std::string& title, auto draw)
            {
                ImGui::SetNextWindowClass(&workspace);
                if (title == details)
                    EditorLayoutDefaults::ConstrainInspectorWindow();
                if (ImGui::Begin(title.c_str(), nullptr, ImGuiWindowFlags_NoCollapse))
                {
                    Focused |= ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
                    draw();
                }
                ImGui::End();
            };
            panel(hierarchy, [&]() { Hierarchy.DrawHierarchy(); });
            panel(design, [&]() { DrawDesign(); });
            panel(details, [&]() { Hierarchy.DrawProperties(); });
            if (auto path = Hierarchy.ConsumeRevealRequest(); !path.empty())
                browser.RevealAsset(path);
        }

        bool Draw(ContentBrowserPanel& browser)
        {
            const auto path = ResolveDocumentPath(Handle);
            const auto name = path.empty() ? std::string("Missing UI asset") : path.filename().u8string();
            const auto title = name + "###UserInterface" + Identifier;
            const auto& style = ImGui::GetStyle();
            const float minimumWidth = WorkspaceWidth() + 2.0f * style.WindowPadding.x;
            ImGui::SetNextWindowSize({std::max(1100.0f, minimumWidth), 690}, ImGuiCond_FirstUseEver);
            ImGui::SetNextWindowSizeConstraints({minimumWidth, style.WindowMinSize.y}, {FLT_MAX, FLT_MAX});
            if (FocusRequested)
                ImGui::SetNextWindowFocus();
            FocusRequested = false;
            bool open = true;
            bool save = false;
            bool undo = false;
            bool redo = false;
            Focused = false;
            CanvasVisible = false;
            const auto cursor = History.GetCursor();
            // 撤销栈达到容量后，新增操作不再改变游标。
            const auto previous = cursor ? &History.GetDescription(cursor - 1) : nullptr;
            const bool visible = ImGui::Begin(title.c_str(), &open, ImGuiWindowFlags_HorizontalScrollbar |
                ImGuiWindowFlags_NoScrollWithMouse | (Dirty ? ImGuiWindowFlags_UnsavedDocument : 0));
            const auto dock = ImGui::GetID("Workspace");
            if (visible)
            {
                Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows);
                save = ImGui::Button("Save");
                ImGui::SameLine();
                ImGui::BeginDisabled(!History.CanUndo());
                undo = ImGui::Button("Undo");
                ImGui::EndDisabled();
                ImGui::SameLine();
                ImGui::BeginDisabled(!History.CanRedo());
                redo = ImGui::Button("Redo");
                ImGui::EndDisabled();
                ImGui::SameLine();
                ResetLayout = ImGui::Button("Reset Layout");
                if (!Status.empty())
                {
                    ImGui::SameLine();
                    ImGui::TextUnformatted(Status.c_str());
                }
                DrawWorkspace(dock, browser);
            }
            else if (LayoutReady)
                ImGui::DockSpace(dock, {}, ImGuiDockNodeFlags_KeepAliveOnly);
            ImGui::End();

            const auto& input = ImGui::GetIO();
            if (Focused && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup))
            {
                save |= input.KeyCtrl && !input.KeyShift && ImGui::IsKeyPressed(ImGuiKey_S, false);
                if (!input.WantTextInput && !ImGui::IsAnyItemActive())
                {
                    undo |= input.KeyCtrl && !input.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false);
                    redo |= input.KeyCtrl && (ImGui::IsKeyPressed(ImGuiKey_Y, false)
                                           || (input.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Z, false)));
                    if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
                        Hierarchy.DeleteSelection();
                }
            }
            if (Drag.Mode != Operation::None && (save || undo || redo || !open || !CanvasVisible))
                FinishInteraction(false);
            if (save || undo || redo || !open || !visible)
                Hierarchy.FinishInspectorEdit();
            if (undo)
                History.Undo();
            if (redo)
                History.Redo();
            if (Hierarchy.HasPendingInspectorEdit() || cursor != History.GetCursor()
                || (cursor && previous != &History.GetDescription(cursor - 1)))
            {
                Dirty = true;
                Status.clear();
            }
            if (save)
                Save();
            if (!open && !Dirty)
                return false;
            if (!open)
                Closing = true;
            if (Closing)
            {
                const auto popup = "Save UI changes?###CloseUI" + Identifier;
                if (!ImGui::IsPopupOpen(popup.c_str()))
                    ImGui::OpenPopup(popup.c_str());
                if (ImGui::BeginPopupModal(popup.c_str(), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
                {
                    ImGui::Text("Save changes to %s?", name.c_str());
                    open = !(ImGui::Button("Save") && Save());
                    ImGui::SameLine();
                    if (ImGui::Button("Discard"))
                        open = false;
                    ImGui::SameLine();
                    if (ImGui::Button("Cancel") || !open)
                    {
                        Closing = false;
                        ImGui::CloseCurrentPopup();
                    }
                    if (!Status.empty())
                        ImGui::TextUnformatted(Status.c_str());
                    ImGui::EndPopup();
                    return open;
                }
            }
            return true;
        }
    };

    void UserInterfaceEditorPanel::Open(AssetHandle handle)
    {
        for (const auto& document : m_Documents)
            if (document->Handle == handle)
            {
                document->FocusRequested = true;
                return;
            }
        // 编辑副本与资源缓存分离，关闭时可以直接放弃未保存的内容。
        auto asset = UserInterfaceAsset::Load(ResolveDocumentPath(handle));
        if (asset)
            m_Documents.push_back(CreateRef<Document>(asset, handle));
        else
            m_LoadFailed = true;
    }

    void UserInterfaceEditorPanel::OnImGuiRender(ContentBrowserPanel& browser)
    {
        if (m_LoadFailed)
        {
            ImGui::OpenPopup("Cannot open UI asset");
            m_LoadFailed = false;
        }
        if (ImGui::BeginPopupModal("Cannot open UI asset", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
        {
            ImGui::TextUnformatted("Check the file and see Console for details.");
            if (ImGui::Button("Close"))
                ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
        m_Focused = false;
        AssetHandle requested = 0;
        for (auto iterator = m_Documents.begin(); iterator != m_Documents.end();)
        {
            auto& document = *iterator;
            if (!document->Draw(browser))
                iterator = m_Documents.erase(iterator);
            else
            {
                if (auto handle = document->Hierarchy.ConsumeUserInterfaceRequest(); handle != 0)
                    requested = handle;
                m_Focused |= document->Focused;
                ++iterator;
            }
        }
        if (requested != 0)
            Open(requested);
    }

    bool UserInterfaceEditorPanel::HasChanges() const
    {
        return std::any_of(m_Documents.begin(), m_Documents.end(),
            [](const auto& document) { return document->HasChanges(); });
    }

    bool UserInterfaceEditorPanel::SaveAll()
    {
        for (auto& document : m_Documents)
            if (document->HasChanges() && !document->Save())
                return false;
        return true;
    }

    void UserInterfaceEditorPanel::Reset()
    {
        m_Documents.clear();
        m_LoadFailed = false;
        m_Focused = false;
    }
}
