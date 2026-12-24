#include "Application.hpp"
#include <imgui.h>
#include <span>

void Application::applyTheme(AppTheme theme)
{
    struct ThemeColorEntry
    {
        ImGuiCol col;
        ImVec4 value;
    };

    struct ThemeDefinition
    {
        AppTheme theme;
        bool lightBase;
        ImVec4 canvasBg;
        ImVec4 canvasGrid;
        std::span<const ThemeColorEntry> colors;
    };

    static constexpr ThemeColorEntry kLightColors[] = {
        {ImGuiCol_WindowBg, {0.95f, 0.96f, 0.98f, 1.00f}},
        {ImGuiCol_ChildBg, {0.98f, 0.98f, 0.99f, 1.00f}},
        {ImGuiCol_PopupBg, {1.00f, 1.00f, 1.00f, 0.98f}},
        {ImGuiCol_Border, {0.80f, 0.82f, 0.86f, 1.00f}},
        {ImGuiCol_FrameBg, {0.90f, 0.91f, 0.94f, 1.00f}},
        {ImGuiCol_Header, {0.22f, 0.52f, 0.88f, 0.25f}},
        {ImGuiCol_HeaderHovered, {0.22f, 0.52f, 0.88f, 0.40f}},
        {ImGuiCol_Button, {0.86f, 0.88f, 0.92f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.22f, 0.52f, 0.88f, 0.35f}},
    };

    static constexpr ThemeColorEntry kNordColors[] = {
        {ImGuiCol_Text, {0.93f, 0.94f, 0.96f, 1.00f}},
        {ImGuiCol_WindowBg, {0.18f, 0.20f, 0.25f, 1.00f}},
        {ImGuiCol_ChildBg, {0.21f, 0.24f, 0.29f, 1.00f}},
        {ImGuiCol_PopupBg, {0.18f, 0.20f, 0.25f, 0.98f}},
        {ImGuiCol_Border, {0.30f, 0.34f, 0.42f, 1.00f}},
        {ImGuiCol_FrameBg, {0.26f, 0.30f, 0.37f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.37f, 0.51f, 0.67f, 1.00f}},
        {ImGuiCol_Header, {0.53f, 0.75f, 0.82f, 0.30f}},
        {ImGuiCol_HeaderHovered, {0.53f, 0.75f, 0.82f, 0.45f}},
        {ImGuiCol_Button, {0.26f, 0.30f, 0.37f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.37f, 0.51f, 0.67f, 0.65f}},
    };

    static constexpr ThemeColorEntry kDraculaColors[] = {
        {ImGuiCol_Text, {0.97f, 0.97f, 0.95f, 1.00f}},
        {ImGuiCol_WindowBg, {0.16f, 0.16f, 0.21f, 1.00f}},
        {ImGuiCol_ChildBg, {0.19f, 0.20f, 0.26f, 1.00f}},
        {ImGuiCol_PopupBg, {0.16f, 0.16f, 0.21f, 0.98f}},
        {ImGuiCol_Border, {0.38f, 0.45f, 0.64f, 0.70f}},
        {ImGuiCol_FrameBg, {0.27f, 0.28f, 0.35f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.74f, 0.58f, 0.98f, 0.85f}},
        {ImGuiCol_Header, {0.74f, 0.58f, 0.98f, 0.30f}},
        {ImGuiCol_HeaderHovered, {1.00f, 0.47f, 0.78f, 0.40f}},
        {ImGuiCol_Button, {0.27f, 0.28f, 0.35f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.74f, 0.58f, 0.98f, 0.50f}},
    };

    static constexpr ThemeColorEntry kGruvboxColors[] = {
        {ImGuiCol_Text, {0.92f, 0.86f, 0.70f, 1.00f}},
        {ImGuiCol_TextDisabled, {0.66f, 0.60f, 0.52f, 1.00f}},
        {ImGuiCol_WindowBg, {0.16f, 0.15f, 0.13f, 1.00f}},
        {ImGuiCol_ChildBg, {0.20f, 0.19f, 0.17f, 1.00f}},
        {ImGuiCol_PopupBg, {0.16f, 0.15f, 0.13f, 0.98f}},
        {ImGuiCol_Border, {0.36f, 0.33f, 0.29f, 1.00f}},
        {ImGuiCol_FrameBg, {0.24f, 0.22f, 0.20f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.31f, 0.29f, 0.25f, 1.00f}},
        {ImGuiCol_Header, {0.56f, 0.45f, 0.26f, 0.45f}},
        {ImGuiCol_HeaderHovered, {0.72f, 0.53f, 0.20f, 0.65f}},
        {ImGuiCol_Button, {0.28f, 0.26f, 0.22f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.72f, 0.45f, 0.15f, 0.75f}},
        {ImGuiCol_ButtonActive, {0.80f, 0.36f, 0.12f, 0.90f}},
        {ImGuiCol_CheckMark, {0.72f, 0.73f, 0.35f, 1.00f}},
        {ImGuiCol_SliderGrab, {0.72f, 0.53f, 0.20f, 1.00f}},
    };

    static constexpr ThemeColorEntry kSolarizedLightColors[] = {
        {ImGuiCol_Text, {0.40f, 0.48f, 0.51f, 1.00f}},
        {ImGuiCol_TextDisabled, {0.55f, 0.62f, 0.63f, 1.00f}},
        {ImGuiCol_WindowBg, {0.99f, 0.96f, 0.89f, 1.00f}},
        {ImGuiCol_ChildBg, {0.93f, 0.91f, 0.82f, 1.00f}},
        {ImGuiCol_PopupBg, {0.99f, 0.96f, 0.89f, 0.99f}},
        {ImGuiCol_Border, {0.80f, 0.78f, 0.69f, 1.00f}},
        {ImGuiCol_FrameBg, {0.92f, 0.89f, 0.80f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.15f, 0.55f, 0.65f, 1.00f}},
        {ImGuiCol_Header, {0.15f, 0.55f, 0.65f, 0.22f}},
        {ImGuiCol_HeaderHovered, {0.15f, 0.55f, 0.65f, 0.38f}},
        {ImGuiCol_Button, {0.87f, 0.84f, 0.75f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.15f, 0.55f, 0.65f, 0.28f}},
        {ImGuiCol_ButtonActive, {0.15f, 0.55f, 0.65f, 0.45f}},
        {ImGuiCol_CheckMark, {0.16f, 0.55f, 0.62f, 1.00f}},
    };

    static constexpr ThemeColorEntry kHighContrastColors[] = {
        {ImGuiCol_Text, {1.00f, 1.00f, 1.00f, 1.00f}},
        {ImGuiCol_TextDisabled, {0.82f, 0.82f, 0.82f, 1.00f}},
        {ImGuiCol_WindowBg, {0.00f, 0.00f, 0.00f, 1.00f}},
        {ImGuiCol_ChildBg, {0.04f, 0.04f, 0.04f, 1.00f}},
        {ImGuiCol_PopupBg, {0.00f, 0.00f, 0.00f, 1.00f}},
        {ImGuiCol_Border, {0.85f, 0.85f, 0.85f, 1.00f}},
        {ImGuiCol_FrameBg, {0.10f, 0.10f, 0.10f, 1.00f}},
        {ImGuiCol_FrameBgHovered, {0.00f, 0.32f, 0.72f, 1.00f}},
        {ImGuiCol_FrameBgActive, {0.00f, 0.42f, 0.90f, 1.00f}},
        {ImGuiCol_TitleBg, {0.00f, 0.00f, 0.00f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.00f, 0.24f, 0.55f, 1.00f}},
        {ImGuiCol_MenuBarBg, {0.00f, 0.00f, 0.00f, 1.00f}},
        {ImGuiCol_Header, {0.00f, 0.32f, 0.72f, 1.00f}},
        {ImGuiCol_HeaderHovered, {0.00f, 0.42f, 0.90f, 1.00f}},
        {ImGuiCol_HeaderActive, {1.00f, 0.75f, 0.00f, 1.00f}},
        {ImGuiCol_Button, {0.10f, 0.10f, 0.10f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.00f, 0.32f, 0.72f, 1.00f}},
        {ImGuiCol_ButtonActive, {0.00f, 0.42f, 0.90f, 1.00f}},
        {ImGuiCol_CheckMark, {1.00f, 0.85f, 0.00f, 1.00f}},
        {ImGuiCol_SliderGrab, {1.00f, 0.85f, 0.00f, 1.00f}},
        {ImGuiCol_SliderGrabActive, {1.00f, 0.65f, 0.00f, 1.00f}},
        {ImGuiCol_Separator, {0.75f, 0.75f, 0.75f, 1.00f}},
        {ImGuiCol_Tab, {0.10f, 0.10f, 0.10f, 1.00f}},
        {ImGuiCol_TabHovered, {0.00f, 0.42f, 0.90f, 1.00f}},
        {ImGuiCol_TabSelected, {0.00f, 0.28f, 0.64f, 1.00f}},
        {ImGuiCol_TabDimmed, {0.05f, 0.05f, 0.05f, 1.00f}},
        {ImGuiCol_TabDimmedSelected, {0.10f, 0.10f, 0.10f, 1.00f}},
    };

    static constexpr ThemeColorEntry kTokyoNightColors[] = {
        {ImGuiCol_Text, {0.75f, 0.79f, 0.96f, 1.00f}},
        {ImGuiCol_TextDisabled, {0.50f, 0.54f, 0.68f, 1.00f}},
        {ImGuiCol_WindowBg, {0.10f, 0.11f, 0.15f, 1.00f}},
        {ImGuiCol_ChildBg, {0.12f, 0.14f, 0.21f, 1.00f}},
        {ImGuiCol_PopupBg, {0.09f, 0.09f, 0.12f, 0.98f}},
        {ImGuiCol_Border, {0.24f, 0.27f, 0.39f, 1.00f}},
        {ImGuiCol_FrameBg, {0.14f, 0.16f, 0.24f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.20f, 0.24f, 0.37f, 1.00f}},
        {ImGuiCol_Header, {0.28f, 0.37f, 0.60f, 0.48f}},
        {ImGuiCol_HeaderHovered, {0.35f, 0.47f, 0.76f, 0.72f}},
        {ImGuiCol_Button, {0.16f, 0.19f, 0.29f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.30f, 0.42f, 0.68f, 0.78f}},
        {ImGuiCol_ButtonActive, {0.25f, 0.55f, 0.72f, 0.90f}},
        {ImGuiCol_CheckMark, {0.49f, 0.64f, 0.97f, 1.00f}},
        {ImGuiCol_SliderGrab, {0.49f, 0.64f, 0.97f, 1.00f}},
    };

    static constexpr ThemeColorEntry kCatppuccinMochaColors[] = {
        {ImGuiCol_Text, {0.80f, 0.84f, 0.96f, 1.00f}},
        {ImGuiCol_TextDisabled, {0.57f, 0.60f, 0.72f, 1.00f}},
        {ImGuiCol_WindowBg, {0.12f, 0.12f, 0.18f, 1.00f}},
        {ImGuiCol_ChildBg, {0.15f, 0.15f, 0.22f, 1.00f}},
        {ImGuiCol_PopupBg, {0.09f, 0.09f, 0.14f, 0.98f}},
        {ImGuiCol_Border, {0.29f, 0.30f, 0.41f, 1.00f}},
        {ImGuiCol_FrameBg, {0.19f, 0.20f, 0.29f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.30f, 0.27f, 0.43f, 1.00f}},
        {ImGuiCol_Header, {0.48f, 0.43f, 0.68f, 0.42f}},
        {ImGuiCol_HeaderHovered, {0.58f, 0.51f, 0.80f, 0.65f}},
        {ImGuiCol_Button, {0.22f, 0.22f, 0.33f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.50f, 0.43f, 0.72f, 0.72f}},
        {ImGuiCol_ButtonActive, {0.58f, 0.48f, 0.80f, 0.88f}},
        {ImGuiCol_CheckMark, {0.71f, 0.71f, 0.96f, 1.00f}},
        {ImGuiCol_SliderGrab, {0.58f, 0.67f, 0.92f, 1.00f}},
    };

    static constexpr ThemeColorEntry kMonokaiColors[] = {
        {ImGuiCol_Text, {0.97f, 0.97f, 0.94f, 1.00f}},
        {ImGuiCol_TextDisabled, {0.65f, 0.65f, 0.61f, 1.00f}},
        {ImGuiCol_WindowBg, {0.15f, 0.15f, 0.13f, 1.00f}},
        {ImGuiCol_ChildBg, {0.18f, 0.18f, 0.16f, 1.00f}},
        {ImGuiCol_PopupBg, {0.12f, 0.12f, 0.11f, 0.98f}},
        {ImGuiCol_Border, {0.32f, 0.32f, 0.29f, 1.00f}},
        {ImGuiCol_FrameBg, {0.22f, 0.22f, 0.20f, 1.00f}},
        {ImGuiCol_TitleBgActive, {0.30f, 0.30f, 0.25f, 1.00f}},
        {ImGuiCol_Header, {0.48f, 0.46f, 0.25f, 0.42f}},
        {ImGuiCol_HeaderHovered, {0.65f, 0.60f, 0.20f, 0.64f}},
        {ImGuiCol_Button, {0.25f, 0.25f, 0.22f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.72f, 0.42f, 0.16f, 0.75f}},
        {ImGuiCol_ButtonActive, {0.82f, 0.25f, 0.36f, 0.90f}},
        {ImGuiCol_CheckMark, {0.65f, 0.88f, 0.18f, 1.00f}},
        {ImGuiCol_SliderGrab, {0.98f, 0.58f, 0.18f, 1.00f}},
    };

    static constexpr ThemeColorEntry kDarkModernColors[] = {
        {ImGuiCol_Text, {0.92f, 0.93f, 0.95f, 1.00f}},
        {ImGuiCol_WindowBg, {0.10f, 0.11f, 0.13f, 1.00f}},
        {ImGuiCol_ChildBg, {0.12f, 0.13f, 0.16f, 1.00f}},
        {ImGuiCol_PopupBg, {0.11f, 0.12f, 0.15f, 0.98f}},
        {ImGuiCol_Border, {0.24f, 0.26f, 0.31f, 1.00f}},
        {ImGuiCol_FrameBg, {0.17f, 0.19f, 0.23f, 1.00f}},
        {ImGuiCol_Header, {0.20f, 0.45f, 0.75f, 0.35f}},
        {ImGuiCol_HeaderHovered, {0.25f, 0.52f, 0.85f, 0.50f}},
        {ImGuiCol_Button, {0.18f, 0.20f, 0.25f, 1.00f}},
        {ImGuiCol_ButtonHovered, {0.25f, 0.52f, 0.85f, 0.45f}},
    };

    static constexpr ThemeDefinition kThemeDefinitions[] = {
        {AppTheme::Light, true, {0.92f, 0.93f, 0.96f, 1.00f}, {0.82f, 0.84f, 0.88f, 0.60f}, kLightColors},
        {AppTheme::Nord, false, {0.16f, 0.18f, 0.22f, 1.00f}, {0.26f, 0.30f, 0.37f, 0.50f}, kNordColors},
        {AppTheme::Dracula, false, {0.13f, 0.14f, 0.18f, 1.00f}, {0.27f, 0.28f, 0.35f, 0.55f}, kDraculaColors},
        {AppTheme::Gruvbox, false, {0.12f, 0.11f, 0.10f, 1.00f}, {0.29f, 0.27f, 0.23f, 0.60f}, kGruvboxColors},
        {AppTheme::SolarizedLight, true, {0.96f, 0.93f, 0.85f, 1.00f}, {0.83f, 0.81f, 0.72f, 0.70f}, kSolarizedLightColors},
        {AppTheme::HighContrast, false, {0.02f, 0.02f, 0.02f, 1.00f}, {0.28f, 0.28f, 0.28f, 1.00f}, kHighContrastColors},
        {AppTheme::TokyoNight, false, {0.08f, 0.09f, 0.13f, 1.00f}, {0.19f, 0.22f, 0.32f, 0.72f}, kTokyoNightColors},
        {AppTheme::CatppuccinMocha, false, {0.10f, 0.10f, 0.15f, 1.00f}, {0.25f, 0.25f, 0.36f, 0.68f}, kCatppuccinMochaColors},
        {AppTheme::Monokai, false, {0.12f, 0.12f, 0.11f, 1.00f}, {0.29f, 0.29f, 0.25f, 0.70f}, kMonokaiColors},
        {AppTheme::DarkModern, false, {0.09f, 0.10f, 0.12f, 1.00f}, {0.22f, 0.24f, 0.28f, 0.45f}, kDarkModernColors},
    };
    const ThemeDefinition *selectedDef = &kThemeDefinitions[std::size(kThemeDefinitions) - 1];
    for (const auto &def : kThemeDefinitions)
    {
        if (def.theme == theme)
        {
            selectedDef = &def;
            break;
        }
    }

    m_currentTheme = theme;
    ImGuiStyle &style = ImGui::GetStyle();
    ImVec4 *colors = style.Colors;

    style.WindowRounding = 5.0f;
    style.FrameRounding = 4.0f;
    style.PopupRounding = 5.0f;
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 4.0f;

    if (selectedDef->lightBase)
        ImGui::StyleColorsLight();
    else
        ImGui::StyleColorsDark();

    for (const auto &entry : selectedDef->colors)
        colors[entry.col] = entry.value;

    ImVec4 canvasBg = selectedDef->canvasBg;
    const ImVec4 canvasGrid = selectedDef->canvasGrid;

    // Keep foreground content crisp while letting the desktop show through UI surfaces.
    const float surfaceOpacity = 1.0f - m_backgroundTransparency;
    for (ImGuiCol color : {ImGuiCol_WindowBg, ImGuiCol_ChildBg, ImGuiCol_PopupBg,
                           ImGuiCol_FrameBg, ImGuiCol_FrameBgHovered, ImGuiCol_FrameBgActive,
                           ImGuiCol_TitleBg, ImGuiCol_TitleBgActive, ImGuiCol_TitleBgCollapsed,
                           ImGuiCol_MenuBarBg, ImGuiCol_ScrollbarBg,
                           ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive,
                           ImGuiCol_Header, ImGuiCol_HeaderHovered, ImGuiCol_HeaderActive,
                           ImGuiCol_Tab, ImGuiCol_TabHovered, ImGuiCol_TabSelected,
                           ImGuiCol_TabDimmed, ImGuiCol_TabDimmedSelected,
                           ImGuiCol_TableHeaderBg,
                           ImGuiCol_TableRowBg, ImGuiCol_TableRowBgAlt,
                           ImGuiCol_ModalWindowDimBg})
        colors[color].w *= surfaceOpacity;

    canvasBg.w *= surfaceOpacity;

    auto applyNodeCanvasStyle = [&](ed::EditorContext *ctx)
    {
        if (!ctx)
            return;
        ed::SetCurrentEditor(ctx);
        ed::GetStyle().Colors[ed::StyleColor_Bg] = canvasBg;
        ed::GetStyle().Colors[ed::StyleColor_Grid] = canvasGrid;
        ed::SetCurrentEditor(nullptr);
    };

    applyNodeCanvasStyle(m_queryContext);
    applyNodeCanvasStyle(m_workflowContext);
    applyNodeCanvasStyle(m_ctePreviewContext);
}
