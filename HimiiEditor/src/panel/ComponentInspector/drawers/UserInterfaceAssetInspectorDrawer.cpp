#include "Hepch.h"
#include "panel/ComponentInspector/ComponentInspectorDrawContext.h"
#include "panel/ComponentInspector/ComponentInspectorHeader.h"
#include "panel/ComponentInspector/ComponentInspectorRegistry.h"
#include "InspectorControls.h"
#include "Module/UserInterface/UserInterfaceAsset.h"
#include "Project/Project.h"
#include <imgui.h>

namespace Himii
{
    namespace
    {
        void DrawReference(ComponentInspectorDrawContext& context, AssetHandle& handle, bool widget)
        {
            auto manager = Project::TryGetAssetManager();
            if (!manager)
                return;
            const auto& registry = manager->GetAssetRegistry();
            const auto found = registry.find(handle);
            const auto name = found == registry.end() ? std::string("None") : found->second.FilePath.filename().u8string();
            SetNextInspectorAsset(handle);
            DrawObjectReferenceField(widget ? "Widget" : "Screen", name.c_str(), handle != 0, {},
                [&]() { handle = 0; },
                [&](const ImGuiPayload* payload)
                {
                    if (!payload || payload->DataSize != sizeof(AssetHandle))
                        return false;
                    const auto candidate = *static_cast<const AssetHandle*>(payload->Data);
                    auto asset = std::dynamic_pointer_cast<UserInterfaceAsset>(manager->GetAsset(candidate));
                    if (!asset || (widget ? !UserInterfaceAsset::CanEmbed(context.userInterfaceAsset, candidate)
                                          : asset->GetKind() != UserInterfaceKind::Screen))
                    {
                        HIMII_CORE_WARNING("Expected a valid {0} reference.", widget ? "non-cyclic Widget" : "Screen");
                        return false;
                    }
                    handle = candidate;
                    return true;
                },
                [&]() { if (context.requestUserInterfaceEditor) context.requestUserInterfaceEditor(handle); },
                "HIMII_UI_ASSET");
        }

        void DrawScreen(ComponentInspectorDrawContext& context)
        {
            auto& screen = context.entity.GetComponent<UserInterfaceScreenComponent>();
            DrawComponentInspectorHeaderUI(context, "UserInterfaceScreenComponent", "UI Screen", {}, [&]()
            {
                DrawReference(context, screen.Screen, false);
                DrawIntControl("Sort Order", screen.SortOrder);
                DrawCheckboxControl("Visible", screen.Visible, true);
                DrawCheckboxControl("Modal", screen.Modal);
                DrawInspectorTooltipIfHovered("Block pointer input to lower screens, even outside buttons.");
            }, [&]() { context.entity.RemoveComponent<UserInterfaceScreenComponent>(); });
        }

        void DrawLayout(ComponentInspectorDrawContext& context)
        {
            auto& layout = context.entity.GetComponent<UserInterfaceLayoutComponent>();
            DrawComponentInspectorHeaderUI(context, "UserInterfaceLayoutComponent", "UI Layout", {}, [&]()
            {
                DrawCheckboxControl("Enabled", layout.Enabled, true);
                const char* directions[] = {"Horizontal", "Vertical", "Grid"};
                const char* positions[] = {"Top Left", "Top Center", "Top Right", "Middle Left", "Center",
                                           "Middle Right", "Bottom Left", "Bottom Center", "Bottom Right"};
                DrawEnumComboControl("Direction", layout.Direction, directions, 3,
                    [&](int index) { layout.Direction = index; }, true);
                DrawEnumComboControl("Alignment", layout.Alignment, positions, 9,
                    [&](int index) { layout.Alignment = index; }, true);
                DrawVec2Control("Spacing", layout.Spacing, 1, 0, 100000, nullptr, true, glm::vec2(8));
                if (layout.Direction == UserInterfaceLayoutComponent::Grid)
                {
                    DrawVec2Control("Cell Size", layout.CellSize, 1, 1, 100000, nullptr, true, glm::vec2(100));
                    DrawIntControl("Columns", layout.Columns, 1, 0, 65536);
                    DrawInspectorTooltipIfHovered("Set to 0 to fit columns to the available width.");
                }
                DrawCheckboxControl("Fill Width", layout.FillWidth);
                DrawCheckboxControl("Fill Height", layout.FillHeight);
                DrawFloatControl("Padding Left", layout.PaddingLeft, 1, 0, 100000);
                DrawFloatControl("Padding Right", layout.PaddingRight, 1, 0, 100000);
                DrawFloatControl("Padding Top", layout.PaddingTop, 1, 0, 100000);
                DrawFloatControl("Padding Bottom", layout.PaddingBottom, 1, 0, 100000);
            }, [&]() { context.entity.RemoveComponent<UserInterfaceLayoutComponent>(); });
        }

        void DrawToggle(ComponentInspectorDrawContext& context)
        {
            auto& control = context.entity.GetComponent<UIToggleComponent>();
            DrawComponentInspectorHeaderUI(context, "UIToggleComponent", "Toggle", {}, [&]()
            {
                DrawCheckboxControl("Interactable", control.Interactable, true);
                DrawCheckboxControl("Is On", control.IsOn, false);
                DrawStdStringControl("Label", control.Label, nullptr, true, "Toggle");
                DrawColorControl("Accent", control.Accent, UIToggleComponent{}.Accent);
            }, [&]() { context.entity.RemoveComponent<UIToggleComponent>(); });
        }

        void DrawSlider(ComponentInspectorDrawContext& context)
        {
            auto& control = context.entity.GetComponent<UISliderComponent>();
            DrawComponentInspectorHeaderUI(context, "UISliderComponent", "Slider", {}, [&]()
            {
                DrawCheckboxControl("Interactable", control.Interactable, true);
                DrawFloatControl("Minimum", control.Minimum, 0.01f, 0, 0, nullptr, nullptr, true, 0);
                DrawFloatControl("Maximum", control.Maximum, 0.01f, 0, 0, nullptr, nullptr, true, 1);
                DrawFloatControl("Value", control.Value, 0.01f, 0, 0, nullptr, nullptr, true, 0.5f);
                DrawCheckboxControl("Whole Numbers", control.WholeNumbers, false);
                DrawCheckboxControl("Vertical", control.Vertical, false);
                DrawColorControl("Accent", control.Accent, UISliderComponent{}.Accent);
            }, [&]() { context.entity.RemoveComponent<UISliderComponent>(); });
        }

        void DrawInputField(ComponentInspectorDrawContext& context)
        {
            auto& control = context.entity.GetComponent<UIInputFieldComponent>();
            DrawComponentInspectorHeaderUI(context, "UIInputFieldComponent", "Input Field", {}, [&]()
            {
                DrawCheckboxControl("Interactable", control.Interactable, true);
                DrawStdStringControl("Text", control.Text, nullptr, true, "");
                DrawStdStringControl("Placeholder", control.Placeholder, nullptr, true, "Enter text");
                DrawIntControl("Character Limit", control.CharacterLimit, 1, 0, 1000000);
                DrawColorControl("Accent", control.Accent, UIInputFieldComponent{}.Accent);
            }, [&]() { context.entity.RemoveComponent<UIInputFieldComponent>(); });
        }

        void DrawDropdown(ComponentInspectorDrawContext& context)
        {
            auto& control = context.entity.GetComponent<UIDropdownComponent>();
            DrawComponentInspectorHeaderUI(context, "UIDropdownComponent", "Dropdown", {}, [&]()
            {
                DrawCheckboxControl("Interactable", control.Interactable, true);
                DrawMultilineTextControl("Options", control.Options, 5);
                DrawInspectorTooltipIfHovered("One option per line. The first option has index 0.");
                DrawIntControl("Selected Index", control.SelectedIndex, 1, 0, 1000000);
                DrawColorControl("Accent", control.Accent, UIDropdownComponent{}.Accent);
            }, [&]() { context.entity.RemoveComponent<UIDropdownComponent>(); });
        }

        void DrawScrollView(ComponentInspectorDrawContext& context)
        {
            auto& control = context.entity.GetComponent<UIScrollViewComponent>();
            DrawComponentInspectorHeaderUI(context, "UIScrollViewComponent", "Scroll View", {}, [&]()
            {
                DrawCheckboxControl("Interactable", control.Interactable, true);
                DrawFloatControl("Content Height", control.ContentHeight, 1, 0, 1000000, nullptr, nullptr, true, 600);
                DrawInspectorTooltipIfHovered("Add child controls and use UI Layout to arrange them.");
                DrawFloatControl("Offset", control.Offset, 1, 0, 1000000, nullptr, nullptr, true, 0);
                DrawFloatControl("Scroll Speed", control.ScrollSpeed, 1, 0, 1000000, nullptr, nullptr, true, 40);
            }, [&]() { context.entity.RemoveComponent<UIScrollViewComponent>(); });
        }

        void DrawWidget(ComponentInspectorDrawContext& context)
        {
            auto& widget = context.entity.GetComponent<UserInterfaceWidgetComponent>();
            DrawComponentInspectorHeaderUI(context, "UserInterfaceWidgetComponent", "UI Widget", {}, [&]()
            {
                DrawReference(context, widget.Widget, true);
            }, [&]() { context.entity.RemoveComponent<UserInterfaceWidgetComponent>(); });
        }

        struct UserInterfaceAssetInspectorRegistration
        {
            UserInterfaceAssetInspectorRegistration()
            {
                auto& registry = ComponentInspectorRegistry::Get();
                registry.RegisterComponentInspector<UIToggleComponent>(
                    "UIToggleComponent", "Toggle", "Button", 7, &DrawToggle);
                registry.RegisterComponentInspector<UISliderComponent>(
                    "UISliderComponent", "Slider", "Button", 8, &DrawSlider);
                registry.RegisterComponentInspector<UIInputFieldComponent>(
                    "UIInputFieldComponent", "Input Field", "Button", 9, &DrawInputField);
                registry.RegisterComponentInspector<UIDropdownComponent>(
                    "UIDropdownComponent", "Dropdown", "Button", 10, &DrawDropdown);
                registry.RegisterComponentInspector<UIScrollViewComponent>(
                    "UIScrollViewComponent", "Scroll View", "Button", 11, &DrawScrollView);
                registry.RegisterComponentInspector<UserInterfaceLayoutComponent>(
                    "UserInterfaceLayoutComponent", "UI Layout", "Rect Transform", 3, &DrawLayout);
                registry.RegisterComponentInspector<UserInterfaceScreenComponent>(
                    "UserInterfaceScreenComponent", "UI Screen", "Canvas", 191, &DrawScreen);
                registry.RegisterComponentInspector<UserInterfaceWidgetComponent>(
                    "UserInterfaceWidgetComponent", "UI Widget", "Image", 2, &DrawWidget);
            }
        };
        UserInterfaceAssetInspectorRegistration registration;
    }
}
