#include "Application.hpp"
#include "UiModalHelpers.hpp"
#include <Localization.hpp>
#include <GLFW/glfw3.h>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <algorithm>
#include <cstring>
#include <filesystem>

void Application::renderFileMenu()
{
    if (!dizui::icons::beginMenu(tr("menu.file")))
        return;

    if (dizui::icons::menuItem(ICON_LC_FILE_PLUS, tr("menu.new_project"), "Ctrl+N"))
        createNewProject(tr("project.default_name"));

    ImGui::Separator();

    if (dizui::icons::menuItem(ICON_LC_FOLDER_OPEN, tr("menu.open"), "Ctrl+O"))
    {
        m_browserCurrentDir = !m_currentProjectFilePath.empty()
                                  ? std::filesystem::path(m_currentProjectFilePath).parent_path()
                                  : std::filesystem::current_path();
        std::memset(m_projectFileNameBuf, 0, sizeof(m_projectFileNameBuf));
        m_showOpenProjectModal = true;
    }

    ImGui::Separator();

    if (dizui::icons::menuItem(ICON_LC_SAVE, tr("menu.save"), "Ctrl+S"))
    {
        if (!m_currentProjectFilePath.empty())
            saveProjectToFile(m_currentProjectFilePath);
        else
            m_showSaveProjectAsModal = true;
    }

    if (dizui::icons::menuItem(ICON_LC_SAVE, tr("menu.save_as"), "Ctrl+Shift+S"))
    {
        if (!m_currentProjectFilePath.empty())
        {
            std::filesystem::path p(m_currentProjectFilePath);
            m_browserCurrentDir = p.parent_path();
            dizui::ui::copyStringToBuffer(m_projectFileNameBuf, p.filename().string());
        }
        else
        {
            m_browserCurrentDir = std::filesystem::current_path();
        }
        m_showNewFolderInput = false;
        m_showSaveProjectAsModal = true;
    }

    ImGui::Separator();

    if (dizui::icons::menuItem(ICON_LC_LOG_OUT, tr("menu.quit"), "Ctrl+Q"))
    {
        if (GLFWwindow *currentWin = glfwGetCurrentContext())
            glfwSetWindowShouldClose(currentWin, GLFW_TRUE);
    }

    ImGui::EndMenu();
}

void Application::renderEditMenu()
{
    if (!dizui::icons::beginMenu(tr("menu.edit")))
        return;

    const bool hasRawSql = (m_rawSqlEditorBuf[0] != '\0');
    const bool hasVisualNodes = !m_visualQueryNodes.empty();
#ifdef __APPLE__
    constexpr const char *undoShortcut = "Cmd+Z";
    constexpr const char *redoShortcut = "Cmd+Shift+Z";
    constexpr const char *copySelectionShortcut = "Cmd+C";
#else
    constexpr const char *undoShortcut = "Ctrl+Z";
    constexpr const char *redoShortcut = "Ctrl+Shift+Z";
    constexpr const char *copySelectionShortcut = "Ctrl+C";
#endif

    if (dizui::icons::menuItem(ICON_LC_UNDO_2, tr("edit_menu.undo"), undoShortcut,
                               false, m_projectHistoryCursor > 0))
        undoProjectHistory();
    if (dizui::icons::menuItem(ICON_LC_REDO_2, tr("edit_menu.redo"), redoShortcut,
                               false, m_projectHistoryCursor < m_projectHistory.size()))
        redoProjectHistory();

    ImGui::Separator();

    if (dizui::icons::menuItem(ICON_LC_ALIGN_LEFT, tr("edit_menu.format_sql"), "Ctrl+Shift+F", false, hasRawSql))
        formatSqlEditorBuffer();

    const bool hasSqlSelection = m_sqlEditorSelectionStart != m_sqlEditorSelectionEnd;
    if (dizui::icons::menuItem(ICON_LC_COPY, tr("edit_menu.copy_selection"), copySelectionShortcut, false, hasSqlSelection))
        copySqlEditorSelectionToClipboard();

    if (dizui::icons::menuItem(ICON_LC_COPY, tr("edit_menu.copy_compiled_sql"), "Ctrl+Shift+C", false, hasVisualNodes))
        copyCompiledSqlToClipboard();

    if (dizui::icons::menuItem(ICON_LC_REFRESH_CW, tr("edit_menu.sync_from_designer"), "Ctrl+Shift+S", false, hasVisualNodes))
        syncCompiledSqlToEditor();

    ImGui::Separator();

    if (dizui::icons::menuItem(ICON_LC_TRASH, tr("edit_menu.clear_sql_editor"), nullptr, false, hasRawSql))
    {
        m_rawSqlEditorBuf.fill('\0');
        addConsoleLog(tr("edit_menu.log_cleared"), LogLevel::Info);
    }

    ImGui::EndMenu();
}

void Application::renderViewMenu()
{
    if (!dizui::icons::beginMenu(tr("menu.view")))
        return;

    if (dizui::icons::menuItem(ICON_LC_TERMINAL, tr("menu.toggle_console"), nullptr, m_showConsolePanel))
    {
        m_showConsolePanel = !m_showConsolePanel;
        if (m_showConsolePanel)
            ImGui::SetWindowFocus("Console & Journaux d'Exécution###ConsoleBottomPanel");
    }

    ImGui::EndMenu();
}

void Application::renderLanguageMenu()
{
    if (!dizui::icons::beginMenu(tr("menu.language")))
        return;

    const bool isFr = (Localization::instance().currentLanguage() == AppLanguage::FR);
    if (isFr)
        ImGui::PushStyleColor(ImGuiCol_Text, dizui::icons::Latte);
    if (ImGui::MenuItem("Français", nullptr, isFr))
        Localization::instance().loadLanguage(AppLanguage::FR);
    if (isFr)
        ImGui::PopStyleColor();

    if (!isFr)
        ImGui::PushStyleColor(ImGuiCol_Text, dizui::icons::Latte);
    if (ImGui::MenuItem("English", nullptr, !isFr))
        Localization::instance().loadLanguage(AppLanguage::EN);
    if (!isFr)
        ImGui::PopStyleColor();

    ImGui::EndMenu();
}

void Application::renderHelpMenu()
{
    if (!dizui::icons::beginMenu(tr("menu.help")))
        return;

    if (dizui::icons::menuItem(ICON_LC_INFO, tr("menu.about")))
        m_showAboutModal = true;

    ImGui::EndMenu();
}

void Application::renderToolbarConnectionSelectors()
{
    if (!m_activeProject)
        return;

    ImGui::SameLine();
    ImGui::Separator();
    ImGui::SameLine();
    ImGui::Dummy(ImVec2(20.0f, 0.0f));

    ImGuiIO &io = ImGui::GetIO();
    ImFont *boldFont = (io.Fonts->Fonts.Size > 2) ? io.Fonts->Fonts[2] : nullptr;
    ImFont *smallFont = (io.Fonts->Fonts.Size > 1) ? io.Fonts->Fonts[0] : nullptr;

    auto renderCompactCombo = [&](const char *labelKey, const char *comboId, const char *preview,
                                  float comboWidth, const auto &drawItems)
    {
        ImGui::SameLine();
        if (boldFont)
            ImGui::PushFont(boldFont);
        ImGui::TextDisabled("%s", tr(labelKey));
        if (boldFont)
            ImGui::PopFont();
        ImGui::SameLine();
        ImGui::Dummy(ImVec2(4.0f, 0.0f));
        ImGui::SameLine();
        ImGui::SetNextItemWidth(comboWidth);

        if (smallFont)
            ImGui::PushFont(smallFont);
        const float rowHeight = ImGui::GetFrameHeight();
        const float comboHeight = ImGui::GetFontSize() + 6.0f;
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + std::max(0.0f, (rowHeight - comboHeight) * 0.5f));
        // Keep the selector shorter than the title/menu bar's generous text padding.
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 3.0f));
        if (ImGui::BeginCombo(comboId, preview))
        {
            drawItems();
            ImGui::EndCombo();
        }
        ImGui::PopStyleVar();
        if (smallFont)
            ImGui::PopFont();
    };

    const auto &logConns = m_activeProject->logicalConnections();
    if (!logConns.empty() && (m_selectedGateway.empty() || !logConns.contains(m_selectedGateway)))
    {
        m_selectedGateway = logConns.begin()->first;
        m_selectedContext.clear();
    }

    const char *gatewayPreview = m_selectedGateway.empty() ? tr("toolbar.connection_placeholder") : m_selectedGateway.c_str();
    renderCompactCombo("toolbar.connection", "##GatewayCombo", gatewayPreview, 250.0f, [&]()
                       {
                           for (const auto &[name, logConn] : logConns)
                           {
                               (void)logConn;
                               if (ImGui::Selectable(name.c_str(), m_selectedGateway == name))
                               {
                                   m_selectedGateway = name;
                                   m_selectedContext.clear();
                               }
                           } });

    ImGui::SameLine();
    ImGui::Dummy(ImVec2(15.0f, 0.0f));

    std::vector<std::string> availableContexts;
    if (logConns.contains(m_selectedGateway))
    {
        const auto &currentGateway = logConns.at(m_selectedGateway);
        for (const auto &[envName, physConn] : currentGateway.environments())
        {
            (void)physConn;
            availableContexts.push_back(envName);
        }

        if (!availableContexts.empty() &&
            std::find(availableContexts.begin(), availableContexts.end(), m_selectedContext) == availableContexts.end())
        {
            m_selectedContext = availableContexts.front();
        }
    }

    const char *contextPreview = m_selectedContext.empty() ? tr("toolbar.context_placeholder") : m_selectedContext.c_str();
    renderCompactCombo("toolbar.context", "##ContextCombo", contextPreview, 120.0f, [&]()
                       {
                           for (const auto &envName : availableContexts)
                           {
                               if (ImGui::Selectable(envName.c_str(), m_selectedContext == envName))
                                   m_selectedContext = envName;
                           } });
}

void Application::renderCustomWindowControls()
{
    const float controlHeight = ImGui::GetFrameHeight();
    auto windowControl = [controlHeight](const char *id, int glyph, const auto &action)
    {
        ImGui::InvisibleButton(id, ImVec2(32.0f, controlHeight + 2.0f));
        const bool hovered = ImGui::IsItemHovered();
        const bool clicked = ImGui::IsItemClicked();
        const ImVec2 min = ImGui::GetItemRectMin();
        const ImVec2 max = ImGui::GetItemRectMax();
        const ImVec2 center((min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f);
        ImDrawList *drawList = ImGui::GetWindowDrawList();

        if (hovered)
        {
            const ImVec4 hoverColor = glyph == 0 ? ImVec4(0.82f, 0.20f, 0.22f, 1.0f)
                                                 : ImGui::GetStyle().Colors[ImGuiCol_ButtonHovered];
            drawList->AddRectFilled(min, max, ImGui::GetColorU32(hoverColor), 5.0f);
        }

        const ImU32 iconColor = ImGui::GetColorU32(hovered && glyph == 0
                                                       ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f)
                                                       : ImVec4(0.78f, 0.80f, 0.84f, 1.0f));
        if (glyph == 0) // Close
        {
            drawList->AddLine(ImVec2(center.x - 5.0f, center.y - 5.0f),
                              ImVec2(center.x + 5.0f, center.y + 5.0f), iconColor, 1.8f);
            drawList->AddLine(ImVec2(center.x + 5.0f, center.y - 5.0f),
                              ImVec2(center.x - 5.0f, center.y + 5.0f), iconColor, 1.8f);
        }
        else if (glyph == 1) // Minimize
        {
            drawList->AddLine(ImVec2(center.x - 6.0f, center.y + 4.0f),
                              ImVec2(center.x + 6.0f, center.y + 4.0f), iconColor, 1.8f);
        }
        else // Maximize
        {
            drawList->AddRect(ImVec2(center.x - 5.5f, center.y - 5.5f),
                              ImVec2(center.x + 5.5f, center.y + 5.5f), iconColor, 0.0f, 0, 1.6f);
        }
        if (clicked)
            action();
    };

    windowControl("##TitleBarClose", 0, [this]()
                  { m_windowManager->closeWindow(); });
    ImGui::SameLine(0.0f, 0.0f);
    windowControl("##TitleBarMinimize", 1, [this]()
                  { m_windowManager->minimizeWindow(); });
    ImGui::SameLine(0.0f, 0.0f);
    windowControl("##TitleBarMaximize", 2, [this]()
                  { m_windowManager->toggleMaximizeWindow(); });
    ImGui::SameLine(0.0f, 4.0f);
}

void Application::renderMainMenuBar()
{
    float menuVerticalPadding = m_windowManager->usesCustomTitleBar() ? 12.0f : 4.0f;
#ifdef __APPLE__
    menuVerticalPadding = 8.0f; // Centre la barre avec la hauteur des 3 boutons natifs macOS
#endif

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, menuVerticalPadding));
    if (ImGui::BeginMainMenuBar())
    {
        if (m_windowManager->usesCustomTitleBar())
            renderCustomWindowControls();
        else
        {
#ifdef __APPLE__
            // Espace réservé aux boutons natifs macOS (fermer, réduire, plein écran)
            ImGui::Dummy(ImVec2(68.0f, 0.0f));
#else
            ImGui::Spacing();
#endif
        }

        ImGui::TextColored(dizui::icons::Niagara, "%s", ICON_LC_CPU);
        ImGui::Spacing();

        ImGuiIO &io = ImGui::GetIO();
        ImFont *menuFont = (io.Fonts->Fonts.Size > 2) ? io.Fonts->Fonts[2] : nullptr;
        if (menuFont)
            ImGui::PushFont(menuFont);
        renderFileMenu();
        renderEditMenu();
        renderViewMenu();
        renderLanguageMenu();
        renderHelpMenu();
        if (menuFont)
            ImGui::PopFont();
        renderToolbarConnectionSelectors();

        float textWidth = ImGui::CalcTextSize("dizui v1.0").x;
        ImGui::SameLine(ImGui::GetWindowWidth() - textWidth - 20.0f);
        ImGui::TextDisabled("dizui v1.0");

#ifdef __APPLE__
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
        {
            m_windowManager->requestWindowMove();
        }
#else
        if (m_windowManager->usesCustomTitleBar() && ImGui::IsWindowHovered() &&
            ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsAnyItemHovered())
        {
            m_windowManager->requestWindowMove();
        }
#endif
        ImGui::EndMainMenuBar();
    }
    ImGui::PopStyleVar();
}
