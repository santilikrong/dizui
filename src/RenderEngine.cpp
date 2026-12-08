
#include "RenderEngine.hpp"
#include "IconsLucide.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <imgui_impl_glfw.h>    // <-- INCLUSION FONDAMENTALE
#include <imgui_impl_opengl3.h> // <-- INCLUSION FONDAMENTALE
#include <GLFW/glfw3.h>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <utility>
#include <vector>

RenderEngine::RenderEngine(GLFWwindow *window)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    // -------------------------------------------------------------------------
    // 0. RECHERCHE MULTIPLATEFORME DE LA POLICE PRINCIPALE (Linux / macOS)
    // -------------------------------------------------------------------------
    std::string resolved_font_path = "";

#ifdef __APPLE__
    std::string home_font = "";
    if (const char *home = std::getenv("HOME"))
        home_font = std::string(home) + "/Users/70075J/Library/Fonts/JetBrainsMono-Regular.ttf";

    for (const auto &candidate : {
             home_font,
             std::string("/Users/70075J/Library/Fonts/JetBrainsMono-Regular.ttf"),
             std::string("/System/Library/Fonts/Supplemental/Menlo.ttc"),
             std::string("/System/Library/Fonts/Supplemental/Arial.ttf"),
             std::string("/System/Library/Fonts/Helvetica.ttc")})
#else
    std::string home_font_1 = "";
    std::string home_font_2 = "";
    if (const char *home = std::getenv("HOME"))
    {
        home_font_1 = std::string(home) + "/.fonts/JetBrainsMono-Regular.ttf";
        home_font_2 = std::string(home) + "/.local/share/fonts/JetBrainsMono-Regular.ttf";
    }

    for (const auto &candidate : {
             home_font_1,
             home_font_2,
             std::string("/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"),
             std::string("/usr/share/fonts/liberation-sans/LiberationSans-Regular.ttf")})
#endif
    {
        if (!candidate.empty() && std::filesystem::exists(candidate) && std::filesystem::file_size(candidate) > 0)
        {
            resolved_font_path = candidate;
            break;
        }
    }


    std::filesystem::path absolute_icon_path = std::filesystem::path(DIZUI_ASSETS_DIR) / "lucide.ttf";
    bool has_lucide = std::filesystem::exists(absolute_icon_path) && std::filesystem::file_size(absolute_icon_path) > 0;

    // Configuration de base pour la fusion des icônes Lucide
    ImFontConfig icons_config;
    icons_config.MergeMode = true;
    icons_config.PixelSnapH = true;
    icons_config.GlyphMinAdvanceX = 16.0f;
    icons_config.GlyphOffset.y = 4.0f;
    static const ImWchar icons_ranges[] = {ICON_MIN_LC, ICON_MAX_LC, 0};

    // -------------------------------------------------------------------------
    // 1. CHARGEMENT DE LA POLICE PRINCIPALE (18.0f) + FUSION LUCIDE
    // -------------------------------------------------------------------------
    ImFont *main_font = nullptr;
    if (!resolved_font_path.empty())
    {
        main_font = io.Fonts->AddFontFromFileTTF(resolved_font_path.c_str(), 16.0f);
    }

    if (main_font == nullptr)
    {
        // Taille explicite obligatoire pour autoriser MergeMode avec ImGui docking récent
        ImFontConfig default_cfg;
        default_cfg.SizePixels = 16.0f;
        main_font = io.Fonts->AddFontDefault(&default_cfg);
    }

    if (has_lucide && main_font != nullptr)
    {
        io.Fonts->AddFontFromFileTTF(absolute_icon_path.string().c_str(), 18.0f, &icons_config, icons_ranges);
    }

    // -------------------------------------------------------------------------
    // 2. CHARGEMENT DE LA POLICE COMPACTE COMBOBOX (15.0f) + FUSION LUCIDE
    // -------------------------------------------------------------------------
    ImFont *small_font = nullptr;
    if (!resolved_font_path.empty())
    {
        small_font = io.Fonts->AddFontFromFileTTF(resolved_font_path.c_str(), 13.0f);
    }

    if (small_font == nullptr)
    {
        ImFontConfig small_default_cfg;
        small_default_cfg.SizePixels = 13.0f;
        small_font = io.Fonts->AddFontDefault(&small_default_cfg);
    }

    if (has_lucide && small_font != nullptr)
    {
        io.Fonts->AddFontFromFileTTF(absolute_icon_path.string().c_str(), 12.0f, &icons_config, icons_ranges);
    }

    // Load a bold face for menu labels, keeping the regular font for the rest of the UI.
    std::vector<std::string> bold_font_candidates;
    if (!resolved_font_path.empty())
    {
        std::string sibling_bold = resolved_font_path;
        const auto regularMarker = sibling_bold.find("Regular");
        if (regularMarker != std::string::npos)
            sibling_bold.replace(regularMarker, 7, "Bold");
        else
            sibling_bold.clear();
        if (!sibling_bold.empty())
            bold_font_candidates.push_back(std::move(sibling_bold));
    }
#ifdef __APPLE__
    bold_font_candidates.insert(bold_font_candidates.end(), {
        "/System/Library/Fonts/Supplemental/Arial Bold.ttf",
        "/System/Library/Fonts/Supplemental/Helvetica Neue Bold.ttf"});
#else
    bold_font_candidates.insert(bold_font_candidates.end(), {
        "/usr/share/fonts/truetype/dejavu/DejaVuSansMono-Bold.ttf",
        "/usr/share/fonts/liberation/LiberationSans-Bold.ttf",
        "/usr/share/fonts/open-sans/OpenSans-Bold.ttf",
        "/usr/share/fonts/google-droid-sans-fonts/DroidSans-Bold.ttf"});
#endif
    ImFont *menu_bold_font = nullptr;
    for (const auto &candidate : bold_font_candidates)
    {
        if (std::filesystem::exists(candidate) && std::filesystem::file_size(candidate) > 0)
        {
            menu_bold_font = io.Fonts->AddFontFromFileTTF(candidate.c_str(), 16.0f);
            if (menu_bold_font)
                break;
        }
    }
    if (!menu_bold_font)
    {
        ImFontConfig menu_font_cfg;
        menu_font_cfg.SizePixels = 16.0f;
        menu_bold_font = io.Fonts->AddFontDefault(&menu_font_cfg);
    }
    if (has_lucide && menu_bold_font)
    {
        icons_config.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(absolute_icon_path.string().c_str(), 18.0f, &icons_config, icons_ranges);
    }

    if (has_lucide)
    {
        std::cout << "[dizui Info] Lucide Icons chargé et fusionné avec succès !" << std::endl;
    }
    else
    {
        std::cerr << "[dizui Error] Fichier d'icônes introuvable : " << absolute_icon_path << std::endl;
    }

    // Configuration de style d'interface
    ImGui::StyleColorsDark();
    ImGuiStyle &style = ImGui::GetStyle();
    style.WindowRounding = 4.0f;
    style.FrameRounding = 3.0f;

    ImGui_ImplGlfw_InitForOpenGL(window, true);
#ifdef __APPLE__
    const char *glsl_version = "#version 150";
#else
    const char *glsl_version = "#version 130";
#endif
    ImGui_ImplOpenGL3_Init(glsl_version);
}


RenderEngine::~RenderEngine()
{
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}

void RenderEngine::startFrame()
{
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

namespace
{
    void beginTransparentCornerMask(const ImDrawList *, const ImDrawCmd *)
    {
        // The four corner polygons are outside the visible rounded window.
        // Blend every covered fragment to transparent black. The mask geometry
        // itself must remain opaque so ImGui does not discard its triangles.
        glEnable(GL_BLEND);
        glBlendFunc(GL_ZERO, GL_ZERO);
    }
}

void RenderEngine::roundWindowCorners(float radius)
{
    if (radius <= 0.0f)
        return;

    ImGuiViewport *viewport = ImGui::GetMainViewport();
    const ImVec2 min = viewport->Pos;
    const ImVec2 max(viewport->Pos.x + viewport->Size.x,
                     viewport->Pos.y + viewport->Size.y);
    const int arcSegments = 12;
    ImDrawList *drawList = ImGui::GetForegroundDrawList(viewport);
    drawList->AddCallback(beginTransparentCornerMask, nullptr);

    auto addCorner = [&](ImVec2 corner, ImVec2 center, float startAngle, float endAngle,
                         bool clockwise)
    {
        ImVec2 points[arcSegments + 2];
        points[0] = corner;
        for (int i = 0; i <= arcSegments; ++i)
        {
            const float t = static_cast<float>(i) / arcSegments;
            const float angle = startAngle + (endAngle - startAngle) * t;
            points[i + 1] = ImVec2(center.x + radius * std::cos(angle),
                                   center.y + radius * std::sin(angle));
        }

        const ImU32 maskColor = IM_COL32(0, 0, 0, 255);
        for (int i = 1; i <= arcSegments; ++i)
        {
            if (clockwise)
                drawList->AddTriangleFilled(points[0], points[i], points[i + 1], maskColor);
            else
                drawList->AddTriangleFilled(points[0], points[i + 1], points[i], maskColor);
        }
    };

    // Each fan fills the square corner outside a quarter-circle of `radius`.
    addCorner(min, ImVec2(min.x + radius, min.y + radius), -IM_PI * 0.5f, -IM_PI, true);
    addCorner(ImVec2(max.x, min.y), ImVec2(max.x - radius, min.y + radius), -IM_PI * 0.5f, 0.0f, false);
    addCorner(max, ImVec2(max.x - radius, max.y - radius), 0.0f, IM_PI * 0.5f, false);
    addCorner(ImVec2(min.x, max.y), ImVec2(min.x + radius, max.y - radius), IM_PI * 0.5f, IM_PI, false);
}

void RenderEngine::endFrame(int display_w, int display_h)
{
    ImGui::Render();
    glViewport(0, 0, display_w, display_h);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
