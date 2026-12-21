#include "Module/UserInterface/ControlValues.h"
#include "ComponentInspectorRegistry.h"

#include "InspectorControls.h"
#include "commands/EditorCommandHistory.h"
#include "Module/Audio/SoundPlayerUtility.h"
#include "Module/Script/ScriptEngine.h"

#include <algorithm>
#include <imgui.h>
#include <imgui_internal.h>

namespace Himii
{
    ComponentInspectorRegistry& ComponentInspectorRegistry::Get()
    {
        static ComponentInspectorRegistry registry;
        return registry;
    }

    const std::vector<ComponentInspectorEntry>& ComponentInspectorRegistry::GetEntries()
    {
        if (!m_IsSorted)
        {
            std::sort(m_Entries.begin(), m_Entries.end(),
                      [](const ComponentInspectorEntry& left, const ComponentInspectorEntry& right)
                      {
                          if (left.displayOrder != right.displayOrder)
                              return left.displayOrder < right.displayOrder;
                          return left.componentTypeKey < right.componentTypeKey;
                      });
            m_IsSorted = true;
        }

        return m_Entries;
    }

    namespace
    {
        // 混合值检测和写入共用相同字段；未被用户修改的轴保留各自的值。
        struct PropertyTransfer
        {
            InspectorPropertyState& state;
            bool collecting;
            std::string changed;
            bool matched = false;

            void Match(const std::string& name)
            {
                if (!state.Filter.empty() && ImStristr(name.c_str(), nullptr, state.Filter.c_str(), nullptr))
                    matched = true;
            }

            template<typename Value>
            bool operator()(const std::string& key, Value& target, const Value& before, const Value& after)
            {
                Match(key);
                const auto assignment = state.Assigned.find(key);
                const unsigned forced = assignment == state.Assigned.end() ? 0 : assignment->second;
                bool modified = false;
                auto transfer = [&](auto& destination, const auto& initial, const auto& value, unsigned mask)
                {
                    if (destination == value)
                        return;
                    if (collecting)
                        state.Mixed[key] |= mask;
                    else if (initial != value || (forced & mask))
                    {
                        destination = value;
                        modified = true;
                        if (changed.empty())
                            changed = key;
                    }
                };
                if constexpr (std::is_same_v<Value, glm::vec2> || std::is_same_v<Value, glm::vec3>)
                {
                    for (int axis = 0; axis < target.length(); ++axis)
                        transfer(target[axis], before[axis], after[axis], 1u << axis);
                }
                else
                    transfer(target, before, after, 1u);
                return modified;
            }
        };

        template<typename Value>
        void TransferScriptValue(PropertyTransfer& field, const std::string& name, ScriptFieldInstance& target,
                                 const ScriptFieldInstance& before, const ScriptFieldInstance& after)
        {
            Value value = target.GetValue<Value>();
            if (field(name, value, before.GetValue<Value>(), after.GetValue<Value>()))
                target.SetValue(value);
        }

        template<typename Component>
        void TransferProperties(PropertyTransfer& field, Component& target, const Component& before,
                                const Component& after)
        {
            if constexpr (std::is_same_v<Component, TransformComponent>)
            {
                field("Position", target.Position, before.Position, after.Position);
                field("Rotation", target.Rotation, before.Rotation, after.Rotation);
                field("Scale", target.Scale, before.Scale, after.Scale);
            }
            else if constexpr (std::is_same_v<Component, RectTransformComponent>)
            {
                field("Anchor Minimum", target.AnchorMinimum, before.AnchorMinimum, after.AnchorMinimum);
                field("Anchor Maximum", target.AnchorMaximum, before.AnchorMaximum, after.AnchorMaximum);
                field("Pivot", target.Pivot, before.Pivot, after.Pivot);
                field("Anchored Position", target.AnchoredPosition, before.AnchoredPosition, after.AnchoredPosition);
                field("Size Delta", target.SizeDelta, before.SizeDelta, after.SizeDelta);
                field("Rotation", target.RotationRadians, before.RotationRadians, after.RotationRadians);
            }
            else if constexpr (std::is_same_v<Component, Rigidbody2DComponent>)
            {
                field("Body Type", target.Type, before.Type, after.Type);
                field("Fixed Rotation", target.FixedRotation, before.FixedRotation, after.FixedRotation);
            }
            else if constexpr (std::is_same_v<Component, BoxCollider2DComponent>)
            {
                field("Offset", target.Offset, before.Offset, after.Offset);
                field("Size", target.Size, before.Size, after.Size);
                field("Density", target.Density, before.Density, after.Density);
                field("Friction", target.Friction, before.Friction, after.Friction);
                field("Restitution", target.Restitution, before.Restitution, after.Restitution);
                field("Restitution Threshold", target.RestitutionThreshold, before.RestitutionThreshold, after.RestitutionThreshold);
                field("Is Trigger", target.IsTrigger, before.IsTrigger, after.IsTrigger);
                field("Layer", target.Layer, before.Layer, after.Layer);
            }
            else if constexpr (std::is_same_v<Component, CircleCollider2DComponent>)
            {
                field("Offset", target.Offset, before.Offset, after.Offset);
                field("Radius", target.Radius, before.Radius, after.Radius);
                field("Density", target.Density, before.Density, after.Density);
                field("Friction", target.Friction, before.Friction, after.Friction);
                field("Restitution", target.Restitution, before.Restitution, after.Restitution);
                field("Restitution Threshold", target.RestitutionThreshold, before.RestitutionThreshold, after.RestitutionThreshold);
                field("Is Trigger", target.IsTrigger, before.IsTrigger, after.IsTrigger);
                field("Layer", target.Layer, before.Layer, after.Layer);
            }
            else if constexpr (std::is_same_v<Component, UserInterfaceLayoutComponent>)
            {
                field("Enabled", target.Enabled, before.Enabled, after.Enabled);
                field("Direction", target.Direction, before.Direction, after.Direction);
                field("Alignment", target.Alignment, before.Alignment, after.Alignment);
                field("Padding Left", target.PaddingLeft, before.PaddingLeft, after.PaddingLeft);
                field("Padding Right", target.PaddingRight, before.PaddingRight, after.PaddingRight);
                field("Padding Top", target.PaddingTop, before.PaddingTop, after.PaddingTop);
                field("Padding Bottom", target.PaddingBottom, before.PaddingBottom, after.PaddingBottom);
                field("Spacing", target.Spacing, before.Spacing, after.Spacing);
                field("Cell Size", target.CellSize, before.CellSize, after.CellSize);
                field("Columns", target.Columns, before.Columns, after.Columns);
                field("Fill Width", target.FillWidth, before.FillWidth, after.FillWidth);
                field("Fill Height", target.FillHeight, before.FillHeight, after.FillHeight);
            }
            else if constexpr (std::is_same_v<Component, UserInterfaceScreenComponent>)
            {
                field("Screen", target.Screen, before.Screen, after.Screen);
                field("Sort Order", target.SortOrder, before.SortOrder, after.SortOrder);
                field("Visible", target.Visible, before.Visible, after.Visible);
                field("Modal", target.Modal, before.Modal, after.Modal);
            }
            else if constexpr (std::is_same_v<Component, UserInterfaceWidgetComponent>)
                field("Widget", target.Widget, before.Widget, after.Widget);
            else if constexpr (std::is_same_v<Component, CanvasComponent>)
            {
                field("Scale Mode", target.ScaleMode, before.ScaleMode, after.ScaleMode);
                field("Reference Resolution", target.ReferenceResolution, before.ReferenceResolution, after.ReferenceResolution);
                if (field.state.Filter.empty() || after.ScaleMode == CanvasScaleMode::ScaleWithScreenSize)
                    field("Match Width Or Height", target.MatchWidthOrHeight, before.MatchWidthOrHeight, after.MatchWidthOrHeight);
            }
            else if constexpr (std::is_same_v<Component, CircleRendererComponent>)
            {
                field("Color", target.Color, before.Color, after.Color);
                if (field.state.Filter.empty())
                    field("Radius", target.Radius, before.Radius, after.Radius);
                field("Thickness", target.Thickness, before.Thickness, after.Thickness);
                field("Fade", target.Fade, before.Fade, after.Fade);
            }
            else if constexpr (std::is_same_v<Component, EnvironmentComponent>)
            {
                field("Enabled", target.Enabled, before.Enabled, after.Enabled);
                field("Environment Map", target.EnvironmentMap, before.EnvironmentMap, after.EnvironmentMap);
                field("Intensity", target.Intensity, before.Intensity, after.Intensity);
                field("Ambient Color", target.AmbientColor, before.AmbientColor, after.AmbientColor);
                field("Ambient Intensity", target.AmbientIntensity, before.AmbientIntensity, after.AmbientIntensity);
            }
            else if constexpr (std::is_same_v<Component, LightComponent>)
            {
                field("Enabled", target.Enabled, before.Enabled, after.Enabled);
                field("Type", target.Type, before.Type, after.Type);
                field("Color", target.Color, before.Color, after.Color);
                field("Intensity", target.Intensity, before.Intensity, after.Intensity);
                if (!field.state.Filter.empty() && field.state.Mixed.count("Type"))
                    return;
                if (field.state.Filter.empty() || after.Type == LightType::Point)
                    field("Range", target.Range, before.Range, after.Range);
                if (field.state.Filter.empty() || after.Type != LightType::Point)
                {
                    field("Cast Shadows", target.CastShadows, before.CastShadows, after.CastShadows);
                    field("Shadow Distance", target.ShadowDistance, before.ShadowDistance, after.ShadowDistance);
                    field("Shadow Map Resolution", target.ShadowMapResolution, before.ShadowMapResolution, after.ShadowMapResolution);
                }
            }
            else if constexpr (std::is_same_v<Component, ParticleEmitterComponent>)
            {
                field("Emitter", target.EmitterHandle, before.EmitterHandle, after.EmitterHandle);
            }
            else if constexpr (std::is_same_v<Component, SoundPlayerComponent>)
            {
                if (field("Sound", target.SoundHandle, before.SoundHandle, after.SoundHandle))
                    target.Sound = after.Sound;
                field.Match("Preview");
                field("Volume", target.Volume, before.Volume, after.Volume);
                field("Mute", target.Mute, before.Mute, after.Mute);
                field("Loop", target.Loop, before.Loop, after.Loop);
                field("Play On Start", target.PlayOnStart, before.PlayOnStart, after.PlayOnStart);
            }
            else if constexpr (std::is_same_v<Component, SpriteAnimationComponent>)
            {
                field("Animation", target.AnimationHandle, before.AnimationHandle, after.AnimationHandle);
                field("Current Animation", target.CurrentAnimationName, before.CurrentAnimationName, after.CurrentAnimationName);
                field("Frame Rate", target.FrameRate, before.FrameRate, after.FrameRate);
                field("Playing", target.Playing, before.Playing, after.Playing);
                field("Preview In Scene", target.PreviewInScene, before.PreviewInScene, after.PreviewInScene);
            }
            else if constexpr (std::is_same_v<Component, SpriteRendererComponent>)
            {
                field("Color", target.Color, before.Color, after.Color);
                field("Sprite", target.SpriteAssetHandle, before.SpriteAssetHandle, after.SpriteAssetHandle);
                field("Variant", target.SpriteAssetHandle, before.SpriteAssetHandle, after.SpriteAssetHandle);
                field("Tiling Factor", target.TilingFactor, before.TilingFactor, after.TilingFactor);
                field("Flip Horizontal", target.FlipHorizontal, before.FlipHorizontal, after.FlipHorizontal);
                field("Sorting Layer", target.SortingLayer, before.SortingLayer, after.SortingLayer);
                field("Sorting Order", target.SortingOrder, before.SortingOrder, after.SortingOrder);
            }
            else if constexpr (std::is_same_v<Component, TilemapComponent>)
            {
                field("Tile Map", target.TileMapHandle, before.TileMapHandle, after.TileMapHandle);
            }
            else if constexpr (std::is_same_v<Component, TilemapCollider2DComponent>)
            {
                field("Enabled", target.Enabled, before.Enabled, after.Enabled);
                field("Merge Adjacent Cells", target.MergeAdjacentCells, before.MergeAdjacentCells, after.MergeAdjacentCells);
            }
            else if constexpr (std::is_same_v<Component, UIToggleComponent>)
            {
                field("Interactable", target.Interactable, before.Interactable, after.Interactable);
                field("Is On", target.IsOn, before.IsOn, after.IsOn);
                field("Label", target.Label, before.Label, after.Label);
                field("Accent", target.Accent, before.Accent, after.Accent);
            }
            else if constexpr (std::is_same_v<Component, UISliderComponent>)
            {
                field("Interactable", target.Interactable, before.Interactable, after.Interactable);
                field("Minimum", target.Minimum, before.Minimum, after.Minimum);
                field("Maximum", target.Maximum, before.Maximum, after.Maximum);
                field("Value", target.Value, before.Value, after.Value);
                field("Whole Numbers", target.WholeNumbers, before.WholeNumbers, after.WholeNumbers);
                field("Vertical", target.Vertical, before.Vertical, after.Vertical);
                field("Accent", target.Accent, before.Accent, after.Accent);
            }
            else if constexpr (std::is_same_v<Component, UIInputFieldComponent>)
            {
                field("Interactable", target.Interactable, before.Interactable, after.Interactable);
                field("Text", target.Text, before.Text, after.Text);
                field("Placeholder", target.Placeholder, before.Placeholder, after.Placeholder);
                field("Character Limit", target.CharacterLimit, before.CharacterLimit, after.CharacterLimit);
                field("Accent", target.Accent, before.Accent, after.Accent);
            }
            else if constexpr (std::is_same_v<Component, UIDropdownComponent>)
            {
                field("Interactable", target.Interactable, before.Interactable, after.Interactable);
                field("Options", target.Options, before.Options, after.Options);
                field("Selected Index", target.SelectedIndex, before.SelectedIndex, after.SelectedIndex);
                field("Accent", target.Accent, before.Accent, after.Accent);
            }
            else if constexpr (std::is_same_v<Component, UIScrollViewComponent>)
            {
                field("Interactable", target.Interactable, before.Interactable, after.Interactable);
                field("Content Height", target.ContentHeight, before.ContentHeight, after.ContentHeight);
                field("Offset", target.Offset, before.Offset, after.Offset);
                field("Scroll Speed", target.ScrollSpeed, before.ScrollSpeed, after.ScrollSpeed);
            }
            else if constexpr (std::is_same_v<Component, UIButtonComponent>)
            {
                field("Interactable", target.Interactable, before.Interactable, after.Interactable);
                field("Normal", target.Colors.NormalColor, before.Colors.NormalColor, after.Colors.NormalColor);
                field("Highlighted", target.Colors.HighlightedColor, before.Colors.HighlightedColor, after.Colors.HighlightedColor);
                field("Pressed", target.Colors.PressedColor, before.Colors.PressedColor, after.Colors.PressedColor);
                field("Disabled", target.Colors.DisabledColor, before.Colors.DisabledColor, after.Colors.DisabledColor);
            }
            else if constexpr (std::is_same_v<Component, UIImageComponent>)
            {
                if (field("Texture", target.TextureHandle, before.TextureHandle, after.TextureHandle))
                    target.Texture = after.Texture;
                field("Color", target.Color, before.Color, after.Color);
            }
            else if constexpr (std::is_same_v<Component, UITextComponent>)
            {
                field("Text", target.TextString, before.TextString, after.TextString);
                field("Color", target.Color, before.Color, after.Color);
                field("Font Size", target.FontSize, before.FontSize, after.FontSize);
                field("Kerning", target.Kerning, before.Kerning, after.Kerning);
                field("Line Spacing", target.LineSpacing, before.LineSpacing, after.LineSpacing);
                field("Horizontal", target.HorizontalAlignment, before.HorizontalAlignment, after.HorizontalAlignment);
                field("Vertical", target.VerticalAlignment, before.VerticalAlignment, after.VerticalAlignment);
                field("Font", target.FontAsset, before.FontAsset, after.FontAsset);
            }
            else if constexpr (std::is_same_v<Component, CameraComponent>)
            {
                field("Primary", target.Primary, before.Primary, after.Primary);
                field("Exposure", target.Exposure, before.Exposure, after.Exposure);
                auto cameraProperty = [&](const char* key, auto getter, auto setter)
                {
                    auto value = (target.Camera.*getter)();
                    if (field(key, value, (before.Camera.*getter)(), (after.Camera.*getter)()))
                        (target.Camera.*setter)(value);
                };
                cameraProperty("Background Color", &SceneCamera::GetBackgroundColor, &SceneCamera::SetBackgroundColor);
                cameraProperty("Projection", &SceneCamera::GetProjectionType, &SceneCamera::SetProjectionType);
                if (!field.state.Filter.empty() && field.state.Mixed.count("Projection"))
                    return;
                if (field.state.Filter.empty() || after.Camera.GetProjectionType() == SceneCamera::ProjectionType::Orthographic)
                    field("Fixed Aspect Ratio", target.FixedAspectRatio, before.FixedAspectRatio, after.FixedAspectRatio);
                if (after.Camera.GetProjectionType() == SceneCamera::ProjectionType::Perspective)
                {
                    cameraProperty("Vertical FOV", &SceneCamera::GetPerspectiveVerticalFOV, &SceneCamera::SetPerspectiveVerticalFOV);
                    cameraProperty("Near", &SceneCamera::GetPerspectiveNearClip, &SceneCamera::SetPerspectiveNearClip);
                    cameraProperty("Far", &SceneCamera::GetPerspectiveFarClip, &SceneCamera::SetPerspectiveFarClip);
                }
                else
                {
                    cameraProperty("Size", &SceneCamera::GetOrthographicSize, &SceneCamera::SetOrthographicSize);
                    cameraProperty("Near", &SceneCamera::GetOrthographicNearClip, &SceneCamera::SetOrthographicNearClip);
                    cameraProperty("Far", &SceneCamera::GetOrthographicFarClip, &SceneCamera::SetOrthographicFarClip);
                }
            }
            else if constexpr (std::is_same_v<Component, MeshComponent>)
            {
                const bool sourceChanged = field("Source", target.Source, before.Source, after.Source);
                if (!field.state.Filter.empty())
                {
                    if (field.state.Mixed.count("Source"))
                        return;
                    if (after.Source == MeshComponent::MeshSource::Builtin)
                    {
                        field.Match("Mesh Type");
                    }
                    else
                    {
                        field.Match("Mesh");
                        if (field.state.Mixed.count("Mesh"))
                            return;
                    }
                    for (size_t index = 0; index < after.MaterialAssetHandles.size(); ++index)
                        field.Match("Material " + std::to_string(index));
                    return;
                }
                field("Mesh Type", target.Type, before.Type, after.Type);
                const bool meshChanged = field("Mesh", target.MeshAssetHandle, before.MeshAssetHandle, after.MeshAssetHandle);
                if (sourceChanged || meshChanged || before.MaterialAssetHandles.size() != after.MaterialAssetHandles.size())
                {
                    target.MaterialAssetHandles = after.MaterialAssetHandles;
                    if (field.changed.empty())
                        field.changed = "Mesh";
                    return;
                }
                for (size_t index = 0; index < after.MaterialAssetHandles.size(); ++index)
                {
                    const auto key = "Material " + std::to_string(index);
                    if (index < target.MaterialAssetHandles.size())
                        field(key, target.MaterialAssetHandles[index], before.MaterialAssetHandles[index],
                              after.MaterialAssetHandles[index]);
                    else if (field.collecting)
                        field.state.Mixed[key] = 1;
                }
            }
            else if constexpr (std::is_same_v<Component, ScriptComponent>)
            {
                if (field("Class Name", target.ClassName, before.ClassName, after.ClassName))
                {
                    target.Fields = after.Fields;
                    return;
                }
                if (target.ClassName != after.ClassName)
                    return;
                if (!field.state.Filter.empty())
                {
                    if (!field.state.Mixed.count("Class Name"))
                        for (const auto& description : ScriptEngine::GetInspectorFields(after.ClassName))
                            if (!description.Hidden)
                                field.Match(description.Name);
                    return;
                }
                for (const auto& [name, value] : after.Fields)
                {
                    auto previous = before.Fields.find(name);
                    auto destination = target.Fields.find(name);
                    if (previous == before.Fields.end() || destination == target.Fields.end()
                        || previous->second.Type != value.Type || destination->second.Type != value.Type)
                        continue;
                    auto transfer = [&](auto sample)
                    {
                        TransferScriptValue<decltype(sample)>(field, name, destination->second, previous->second, value);
                    };
                    switch (value.Type)
                    {
                        case ScriptFieldType::Float: transfer(0.0f); break;
                        case ScriptFieldType::Int:
                        case ScriptFieldType::KeyCode: transfer(0); break;
                        case ScriptFieldType::Bool: transfer(false); break;
                        case ScriptFieldType::Vector2: transfer(glm::vec2{}); break;
                        case ScriptFieldType::Vector3: transfer(glm::vec3{}); break;
                        case ScriptFieldType::Vector4: transfer(glm::vec4{}); break;
                        case ScriptFieldType::String: transfer(std::string{}); break;
                        case ScriptFieldType::Entity:
                        case ScriptFieldType::Button: transfer(UUID(0)); break;
                        default: break;
                    }
                }
            }
            else
                static_assert(std::is_same_v<Component, NativeScriptComponent>,
                              "请为新增组件登记可批量编辑的属性。");
        }

        template<typename Component>
        Component EditableCopy(Component value)
        {
            if constexpr (std::is_same_v<Component, Rigidbody2DComponent>)
                value.RuntimeBody = nullptr;
            else if constexpr (std::is_same_v<Component, BoxCollider2DComponent>
                               || std::is_same_v<Component, CircleCollider2DComponent>)
                value.RuntimeFixture = nullptr;
            else if constexpr (std::is_same_v<Component, SoundPlayerComponent>)
            {
                value.RuntimeVoiceHandle = AudioEngine::InvalidVoiceHandle;
                value.RuntimePaused = false;
            }
            else if constexpr (std::is_same_v<Component, UIButtonComponent>)
                value.IsPointerInside = value.IsPressed = value.WasClickedThisFrame = false;
            else if constexpr (std::is_same_v<Component, ParticleEmitterComponent>)
                value.EmissionAccumulator = 0.0f;
            else if constexpr (std::is_same_v<Component, SpriteAnimationComponent>)
            {
                value.CurrentFrame = 0;
                value.Timer = 0.0f;
                value.PlaybackDirection = 1;
            }
            else if constexpr (std::is_same_v<Component, TransformComponent>
                               || std::is_same_v<Component, RectTransformComponent>)
                value.WorldTransformDirty = true;
            return value;
        }

        template<typename Component>
        void ApplyValue(const Ref<Scene>& scene, Entity entity, const Component& value)
        {
            if constexpr (std::is_same_v<Component, SoundPlayerComponent>)
                SoundPlayerUtility::Stop(entity.GetComponent<SoundPlayerComponent>());
            entity.AddOrReplaceComponent<Component>(value);
            if constexpr (std::is_same_v<Component, TransformComponent>
                          || std::is_same_v<Component, RectTransformComponent>)
                scene->NotifyEntityLocalTransformChanged(entity);
        }

        template<typename Component>
        class InspectorChange final : public IEditorCommand
        {
        public:
            struct Change
            {
                UUID identifier;
                Component before, after;
            };
            Ref<Scene> scene;
            std::vector<Change> changes;

            void Execute() override
            {
                if (!firstExecution)
                    Restore(true);
                firstExecution = false;
            }

            void Undo() override { Restore(false); }

            bool TryMerge(const IEditorCommand& other) override
            {
                auto next = dynamic_cast<const InspectorChange*>(&other);
                if (!next || scene != next->scene || Description != next->Description
                    || changes.size() != next->changes.size())
                    return false;
                for (size_t index = 0; index < changes.size(); ++index)
                    if (changes[index].identifier != next->changes[index].identifier)
                        return false;
                for (size_t index = 0; index < changes.size(); ++index)
                    changes[index].after = next->changes[index].after;
                return true;
            }

        private:
            void Restore(bool forward)
            {
                for (const auto& change : changes)
                {
                    Entity entity = scene->GetEntityByUUID(change.identifier);
                    if (entity && entity.HasComponent<Component>())
                        ApplyValue(scene, entity, forward ? change.after : change.before);
                }
            }

            bool firstExecution = true;
        };

        template<typename Component>
        constexpr bool structural = std::is_same_v<Component, TransformComponent>
                                 || std::is_same_v<Component, RectTransformComponent>;

        template<typename Component>
        bool PasteNewComponent(ComponentInspectorDrawContext& context, const std::string& name, bool apply)
        {
            if constexpr (std::is_same_v<Component, UserInterfaceWidgetComponent>)
                return false;
            if constexpr (structural<Component> || std::is_same_v<Component, CanvasComponent>)
                return false;
            constexpr bool universal = std::is_same_v<Component, ScriptComponent>
                                    || std::is_same_v<Component, SoundPlayerComponent>;
            constexpr bool userInterface = std::is_same_v<Component, UserInterfaceWidgetComponent>
                                        || std::is_same_v<Component, UserInterfaceLayoutComponent>
                                        || std::is_same_v<Component, CanvasComponent>
                                        || std::is_same_v<Component, UIImageComponent>
                                        || std::is_same_v<Component, UITextComponent>
                                        || std::is_same_v<Component, UIToggleComponent>
                                        || std::is_same_v<Component, UISliderComponent>
                                        || std::is_same_v<Component, UIInputFieldComponent>
                                        || std::is_same_v<Component, UIDropdownComponent>
                                        || std::is_same_v<Component, UIScrollViewComponent>
                                        || std::is_same_v<Component, UIButtonComponent>;
            bool missing = false;
            for (Entity entity : context.targets)
            {
                if (!universal && entity.HasComponent<RectTransformComponent>() != userInterface)
                    return false;
                if constexpr (std::is_same_v<Component, UserInterfaceLayoutComponent>)
                    if (entity.HasComponent<UserInterfaceWidgetComponent>())
                        return false;
                if constexpr (std::is_same_v<Component, UIButtonComponent>
                              || std::is_same_v<Component, UIToggleComponent>
                              || std::is_same_v<Component, UISliderComponent>
                              || std::is_same_v<Component, UIInputFieldComponent>
                              || std::is_same_v<Component, UIDropdownComponent>
                              || std::is_same_v<Component, UIScrollViewComponent>)
                {
                    if (!entity.HasComponent<Component>() && (entity.HasComponent<UIButtonComponent>()
                        || entity.HasComponent<UIToggleComponent>()
                        || entity.HasComponent<UISliderComponent>()
                        || entity.HasComponent<UIInputFieldComponent>()
                        || entity.HasComponent<UIDropdownComponent>()
                        || entity.HasComponent<UIScrollViewComponent>()))
                        return false;
                }
                missing |= !entity.HasComponent<Component>();
            }
            if (!apply || !missing)
                return missing;
            auto group = CreateScope<EditorCommandGroup>();
            group->Description = "Paste New " + name;
            for (Entity entity : context.targets)
            {
                if (entity.HasComponent<Component>())
                    continue;
                entity.AddComponent<Component>(std::any_cast<const Component&>(*context.clipboard));
                group->Add(ComponentPresenceCommand::Capture<Component>(context.scene, entity, true));
            }
            context.commandHistory->Execute(std::move(group));
            return true;
        }

        template<typename Component>
        void DrawEditable(const ComponentInspectorEntry& entry, ComponentInspectorDrawContext& context,
                          bool& visible)
        {
            InspectorPropertyState state;
            state.LabelWidth = context.labelWidth;
            state.RevealAsset = context.revealAsset;
            if constexpr (std::is_same_v<Component, ScriptComponent>)
            {
                const auto& script = context.entity.GetComponent<ScriptComponent>();
                if (context.commandHistory && ScriptEngine::EntityClassExists(script.ClassName))
                {
                    for (Entity entity : context.targets)
                        if (entity.GetComponent<ScriptComponent>().ClassName == script.ClassName)
                            ScriptEngine::GetScriptFieldMap(entity);
                }
            }
            auto& inspected = context.entity.GetComponent<Component>();
            PropertyTransfer comparison{state, true};
            for (Entity entity : context.targets)
                if (entity != context.entity)
                    TransferProperties(comparison, entity.GetComponent<Component>(), inspected, inspected);
            if (!context.search.empty() && !ImStristr(entry.displayName.c_str(), nullptr, context.search.c_str(), nullptr))
            {
                state.Filter = context.search;
                PropertyTransfer search{state, true};
                if constexpr (std::is_same_v<Component, RectTransformComponent>)
                {
                    if (context.entity.HasComponent<CanvasComponent>())
                        search.Match("Resolved Size");
                    else if (std::any_of(context.targets.begin(), context.targets.end(), [&](Entity entity)
                             { return context.scene && context.scene->IsLayoutControlled(entity); }))
                    {
                        search.Match("Controlled By");
                        if (context.targets.size() == 1)
                        {
                            search.Match("Resolved Size");
                            const auto& layout = context.scene->GetParentEntity(context.entity).GetComponent<UserInterfaceLayoutComponent>();
                            if (layout.Direction != UserInterfaceLayoutComponent::Grid && !(layout.FillWidth && layout.FillHeight))
                                search.Match("Size Delta");
                        }
                    }
                    else if (context.userInterfaceDocument && context.targets.size() == 1 &&
                             context.scene->GetParentEntity(context.entity))
                    {
                        search.Match("Anchor Preset");
                        search.Match("Anchor Minimum");
                        search.Match("Anchor Maximum");
                        search.Match("Pivot");
                        search.Match("Rotation");
                        const auto span = inspected.AnchorMaximum - inspected.AnchorMinimum;
                        if (span == glm::vec2(0))
                        {
                            if (ImStricmp(state.Filter.c_str(), "Width") == 0 || ImStricmp(state.Filter.c_str(), "Height") == 0)
                                state.Filter = "Size";
                            if (ImStricmp(state.Filter.c_str(), "Position X") == 0 || ImStricmp(state.Filter.c_str(), "Position Y") == 0)
                                state.Filter = "Position";
                            search.Match("Anchored Position");
                            search.Match("Size Delta");
                        }
                        else
                        {
                            search.Match(span.x > 0 ? "Left" : "Position X");
                            search.Match(span.x > 0 ? "Right" : "Width");
                            search.Match(span.y > 0 ? "Bottom" : "Position Y");
                            search.Match(span.y > 0 ? "Top" : "Height");
                        }
                    }
                    else
                        TransferProperties(search, inspected, inspected, inspected);
                }
                else
                    TransferProperties(search, inspected, inspected, inspected);
                if (!search.matched)
                    return;
            }
            auto draw = [&]()
            {
                DrawInspectorProperties(state, [&]() { entry.drawInspectorUI(context); });
                // 搜索条件只影响显示，不参与本帧修改的比较和写入。
                state.Filter.clear();
            };
            visible = true;
            context.action = ComponentAction::None;
            context.canRemove = !structural<Component>
                && !(context.userInterfaceDocument && std::is_same_v<Component, CanvasComponent>);
            context.readOnly = std::is_same_v<Component, RectTransformComponent>
                    && std::any_of(context.targets.begin(), context.targets.end(),
                                   [](Entity entity) { return entity.HasComponent<CanvasComponent>(); });
            if (!context.commandHistory)
            {
                if constexpr (structural<Component>)
                {
                    Component previous = context.entity.GetComponent<Component>();
                    draw();
                    InspectorPropertyState runtimeState;
                    PropertyTransfer transfer{runtimeState, false};
                    const auto& value = context.entity.GetComponent<Component>();
                    Component difference = previous;
                    TransferProperties(transfer, difference, previous, value);
                    if (!transfer.changed.empty())
                        context.scene->NotifyEntityLocalTransformChanged(context.entity);
                }
                else
                    draw();
                return;
            }
            context.canPaste = !context.readOnly && context.clipboard->type() == typeid(Component);
            const Component before = context.entity.GetComponent<Component>();

            draw();
            if (context.action == ComponentAction::Copy)
            {
                *context.clipboard = EditableCopy(before);
                return;
            }
            if (context.action == ComponentAction::PasteAsNew)
            {
                ComponentInspectorRegistry::Get().PasteAsNew(context, true);
                return;
            }
            if (context.action == ComponentAction::Remove)
            {
                auto group = CreateScope<EditorCommandGroup>();
                group->Description = "Remove " + entry.displayName;
                for (Entity entity : context.targets)
                {
                    if constexpr (std::is_same_v<Component, SoundPlayerComponent>)
                        SoundPlayerUtility::Stop(entity.GetComponent<SoundPlayerComponent>());
                    group->Add(ComponentPresenceCommand::Capture<Component>(context.scene, entity, false));
                    entry.removeComponent(entity);
                }
                context.commandHistory->Execute(std::move(group));
                return;
            }
            if (context.readOnly)
                return;

            const bool replace = context.action == ComponentAction::Reset || context.action == ComponentAction::Paste;
            const Component& after = context.entity.GetComponent<Component>();
            PropertyTransfer transfer{state, false};
            if (!replace)
            {
                Component difference = before;
                TransferProperties(transfer, difference, before, after);
                if (transfer.changed.empty() && state.Assigned.empty())
                    return;
            }

            auto command = CreateScope<InspectorChange<Component>>();
            command->scene = context.scene;
            command->changes.reserve(context.targets.size());
            for (Entity entity : context.targets)
            {
                const Component& original = entity == context.entity ? before : entity.GetComponent<Component>();
                Component value = original;
                if (replace)
                    value = context.action == ComponentAction::Reset ? Component{} :
                            std::any_cast<const Component&>(*context.clipboard);
                else if (entity == context.entity)
                    value = after;
                else
                    TransferProperties(transfer, value, before, after);

                if constexpr (std::is_same_v<Component, UISliderComponent>)
                    value.Value = ControlValues::SliderValue(value, value.Value);
                if constexpr (std::is_same_v<Component, UIDropdownComponent>)
                    value.SelectedIndex = ControlValues::Selection(value, value.SelectedIndex);
                if constexpr (std::is_same_v<Component, UIInputFieldComponent>)
                    ControlValues::Limit(value);
                if constexpr (std::is_same_v<Component, UIScrollViewComponent>)
                    value.Offset = ControlValues::ScrollOffset(value, entity.GetComponent<RectTransformComponent>().ResolvedSize.y, value.Offset);
                if constexpr (std::is_same_v<Component, RectTransformComponent>)
                    value.AnchorMaximum = glm::max(value.AnchorMaximum, value.AnchorMinimum);
                if constexpr (std::is_same_v<Component, SpriteAnimationComponent>)
                    if (value.AnimationHandle != original.AnimationHandle || value.CurrentAnimationName != original.CurrentAnimationName)
                        value = EditableCopy(value);
                command->changes.push_back({entity.GetUUID(), original, value});
            }
            if (!replace && transfer.changed.empty())
                return;
            for (auto& change : command->changes)
            {
                Entity entity = context.scene->GetEntityByUUID(change.identifier);
                if (replace || entity != context.entity || std::is_same_v<Component, UISliderComponent>
                    || std::is_same_v<Component, UIDropdownComponent> || std::is_same_v<Component, UIInputFieldComponent>
                    || std::is_same_v<Component, UIScrollViewComponent>)
                    ApplyValue(context.scene, entity, change.after);
                else if constexpr (structural<Component>)
                    context.scene->NotifyEntityLocalTransformChanged(entity);
            }
            if (replace)
            {
                command->Description = (context.action == ComponentAction::Reset ? "Reset " : "Paste ") + entry.displayName;
                context.commandHistory->Execute(std::move(command));
            }
            else
            {
                command->Description = entry.displayName + " / " + transfer.changed;
                context.recordChange(std::move(command));
            }
        }

        template<typename... Components, typename Function>
        bool VisitComponent(const std::type_info& type, entt::type_list<Components...>, Function function)
        {
            return ((type == typeid(Components) && function(static_cast<Components*>(nullptr))) || ...);
        }
    }

    bool ComponentInspectorRegistry::PasteAsNew(ComponentInspectorDrawContext& context, bool apply)
    {
        if (!context.clipboard || !context.clipboard->has_value() || !context.commandHistory)
            return false;
        for (const auto& entry : GetEntries())
            if (*entry.type == context.clipboard->type())
                return VisitComponent(*entry.type, SceneInternal::EntityComponents{}, [&](auto* component)
                {
                    return PasteNewComponent<std::remove_pointer_t<decltype(component)>>(context, entry.displayName, apply);
                });
        return false;
    }

    void ComponentInspectorRegistry::DrawAll(ComponentInspectorDrawContext& context)
    {
        context.canPasteAsNew = PasteAsNew(context, false);
        bool visible = false;
        std::vector<std::pair<const ComponentInspectorEntry*, size_t>> partial;
        for (const auto& entry : GetEntries())
        {
            if (!entry.drawInspectorUI)
                continue;
            const size_t count = std::count_if(context.targets.begin(), context.targets.end(), entry.hasComponent);
            if (count != context.targets.size())
            {
                if (count && (context.search.empty() || ImStristr(entry.displayName.c_str(), nullptr, context.search.c_str(), nullptr)))
                    partial.emplace_back(&entry, count);
                continue;
            }
            if (!entry.hasComponent(context.entity))
                continue;
            VisitComponent(*entry.type, SceneInternal::EntityComponents{}, [&](auto* component)
            {
                DrawEditable<std::remove_pointer_t<decltype(component)>>(entry, context, visible);
                return true;
            });
        }
        if (!partial.empty())
        {
            DrawInspectorSectionHeader("On some entities", "Add the component to the remaining entities to edit it together.");
            InspectorPropertyState summaryState;
            summaryState.LabelWidth = context.labelWidth;
            for (const auto& [entry, count] : partial)
            {
                const std::string summary = std::to_string(count) + " / " + std::to_string(context.targets.size());
                DrawInspectorProperties(summaryState, [&]()
                {
                    DrawReadOnlyTextControl(entry->displayName.c_str(), summary.c_str());
                });
            }
        }
        else if (!visible)
            ImGui::TextDisabled(context.search.empty() ? "No shared components" : "No matching properties");
    }
} // namespace Himii

