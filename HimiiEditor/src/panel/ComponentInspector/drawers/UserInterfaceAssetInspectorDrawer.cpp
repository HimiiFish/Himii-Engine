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
                DrawInspectorSectionHeader("Padding");
                DrawFloatControl("Padding Left", layout.PaddingLeft, 1, 0, 100000);
                DrawFloatControl("Padding Right", layout.PaddingRight, 1, 0, 100000);
                DrawFloatControl("Padding Top", layout.PaddingTop, 1, 0, 100000);
                DrawFloatControl("Padding Bottom", layout.PaddingBottom, 1, 0, 100000);
            }, [&]() { context.entity.RemoveComponent<UserInterfaceLayoutComponent>(); });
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
                registry.RegisterComponentInspector<UserInterfaceLayoutComponent>(
                    "UserInterfaceLayoutComponent", "UI Layout", "Rect Transform", 201, &DrawLayout);
                registry.RegisterComponentInspector<UserInterfaceScreenComponent>(
                    "UserInterfaceScreenComponent", "UI Screen", "Canvas", 191, &DrawScreen);
                registry.RegisterComponentInspector<UserInterfaceWidgetComponent>(
                    "UserInterfaceWidgetComponent", "UI Widget", "Image", 192, &DrawWidget);
            }
        };
        UserInterfaceAssetInspectorRegistration registration;
    }
}
