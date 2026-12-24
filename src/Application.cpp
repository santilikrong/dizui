#include "Application.hpp"
#include <Localization.hpp>
#include "AboutModal.hpp"
#include "SqlEditorHelpers.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <GLFW/glfw3.h>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <tuple>

#include <log4cxx/appenderskeleton.h>
#include <log4cxx/spi/loggingevent.h>

class DizuiConsoleAppender : public log4cxx::AppenderSkeleton
{
public:
    explicit DizuiConsoleAppender(Application *app) : m_app(app) {}

    void close() override {}
    bool requiresLayout() const override { return false; }

protected:
    void append(const log4cxx::spi::LoggingEventPtr &event, log4cxx::helpers::Pool &) override
    {
        if (!m_app || !event)
            return;

        std::string msg = event->getRenderedMessage();
        auto levelInt = event->getLevel()->toInt();

        if (levelInt >= log4cxx::Level::ERROR_INT)
            m_app->addConsoleLog(msg, Application::LogLevel::Error);
        else if (levelInt >= log4cxx::Level::WARN_INT)
            m_app->addConsoleLog(msg, Application::LogLevel::Warning);
        else
            m_app->addConsoleLog(msg, Application::LogLevel::Info);
    }

private:
    Application *m_app = nullptr;
};

namespace
{
    class GuiStreamRedirector : public std::streambuf
    {
    public:
        GuiStreamRedirector(std::ostream &stream, std::function<void(const std::string &)> callback)
            : m_stream(stream), m_oldBuf(stream.rdbuf()), m_callback(std::move(callback))
        {
            m_stream.rdbuf(this);
        }

        ~GuiStreamRedirector() override
        {
            if (m_oldBuf)
                m_stream.rdbuf(m_oldBuf);
        }

    protected:
        int overflow(int c) override
        {
            if (c != EOF)
            {
                char ch = static_cast<char>(c);
                if (m_oldBuf)
                    m_oldBuf->sputc(ch);

                if (ch == '\n')
                {
                    if (!m_lineBuffer.empty())
                    {
                        m_callback(m_lineBuffer);
                        m_lineBuffer.clear();
                    }
                }
                else if (ch != '\r')
                {
                    m_lineBuffer.push_back(ch);
                }
            }
            return c;
        }

    private:
        std::ostream &m_stream;
        std::streambuf *m_oldBuf;
        std::function<void(const std::string &)> m_callback;
        std::string m_lineBuffer;
    };

    std::unique_ptr<GuiStreamRedirector> g_coutRedirector;
    std::unique_ptr<GuiStreamRedirector> g_cerrRedirector;
}

Application::Application()
{
    auto rootLogger = log4cxx::Logger::getRootLogger();
    rootLogger->addAppender(std::make_shared<DizuiConsoleAppender>(this));

    Localization::instance().loadLanguage(AppLanguage::FR);

    g_coutRedirector = std::make_unique<GuiStreamRedirector>(std::cout, [this](const std::string &line)
                                                             {
        LogLevel lvl = LogLevel::Info;
        if (line.find("succès") != std::string::npos || line.find("OK") != std::string::npos)
            lvl = LogLevel::Success;
        addConsoleLog(line, lvl); });

    g_cerrRedirector = std::make_unique<GuiStreamRedirector>(std::cerr, [this](const std::string &line)
                                                             { addConsoleLog(line, LogLevel::Error); });

    m_windowManager = std::make_unique<WindowManager>(2200, 1200, "dizui - Linux C++20 Workspace");
    m_renderEngine = std::make_unique<RenderEngine>(m_windowManager->getNativeWindow());

    ed::Config canvasConfig;
    canvasConfig.SettingsFile = nullptr;
    canvasConfig.NavigateButtonIndex = 1;    // 1 = Clic droit maintenu pour déplacer le canevas (0 = Gauche, 2 = Molette)
    canvasConfig.ContextMenuButtonIndex = 2; // 2 = Clic molette pour menu contextuel (libère le clic droit pour le Pan)
    canvasConfig.EnableSmoothZoom = true;

    m_workflowContext = ed::CreateEditor(&canvasConfig);
    m_queryContext = ed::CreateEditor(&canvasConfig);

#ifdef __APPLE__
    auto res = cppsqlx::DataIntegrationProject::loadFromDisk("/Users/70075J/cppsqlx/projects/finance/project.json");
#else
    auto res = cppsqlx::DataIntegrationProject::loadFromDisk("/home/santili/cppsqlx/projects/finance/project.json");
#endif

    if (res)
    {
        m_activeProject = std::make_unique<cppsqlx::DataIntegrationProject>(std::move(*res));
        m_activeProject->resolveDependencies();

        if (m_activeProject->logicalConnections().empty())
        {
            cppsqlx::LogicalConnection mockGateway("Finance_DB_Gateway");
            for (const auto &[name, physConn] : m_activeProject->physicalConnections())
                mockGateway.registerEnvironment(name, physConn);
            m_activeProject->logicalConnections().insert_or_assign("Finance_DB_Gateway", std::move(mockGateway));
        }
    }

    if (!m_activeProject)
        createNewProject("Nouveau_Projet");

    applyTheme(AppTheme::Nord);
}

Application::~Application()
{
    if (m_workflowContext)
        ed::DestroyEditor(m_workflowContext);
    if (m_queryContext)
        ed::DestroyEditor(m_queryContext);
    g_coutRedirector.reset();
    g_cerrRedirector.reset();

    if (m_ctePreviewContext)
    {
        ed::DestroyEditor(m_ctePreviewContext);
        m_ctePreviewContext = nullptr;
    }
}

void Application::run()
{
    while (!m_windowManager->shouldClose())
    {
        m_windowManager->pollEvents();
        m_windowManager->handleCustomResize();
        m_renderEngine->startFrame();

        renderUI();

        int display_w = 0;
        int display_h = 0;
        glfwGetFramebufferSize(m_windowManager->getNativeWindow(), &display_w, &display_h);
        m_renderEngine->endFrame(display_w, display_h);
        m_windowManager->swapBuffers();
    }
}

void Application::renderUI()
{
    renderMainMenuBar();
    renderStatusBar();
    renderMainDockSpace();
    handleGlobalShortcuts();

    renderLeftSidebar();
    renderMainContentZone();
    renderConsolePanel();
    renderQueryResultsPanel();
    renderQueryFolderModals();
    renderAiAssistantPanel();
    renderGlobalModals();
    dizui::ui::renderAboutModal(m_showAboutModal);

    if (m_windowManager->usesCustomTitleBar())
        m_renderEngine->roundWindowCorners(14.0f);
}

void Application::renderMainDockSpace()
{
    ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImVec4 workspaceEdge = ImGui::GetStyle().Colors[ImGuiCol_WindowBg];
    workspaceEdge.w = 1.0f;
    ImGui::GetBackgroundDrawList(viewport)->AddRectFilled(
        viewport->WorkPos,
        ImVec2(viewport->WorkPos.x + viewport->WorkSize.x,
               viewport->WorkPos.y + ImGui::GetStyle().WindowPadding.y + 4.0f),
        ImGui::GetColorU32(workspaceEdge));

    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);
    ImGui::SetNextWindowViewport(viewport->ID);

    ImGuiWindowFlags hostFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                 ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoBackground;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin("DizuiWorkspaceHost", nullptr, hostFlags);
    ImGui::PopStyleVar(3);

    ImGuiID dockspaceId = ImGui::GetID("DizuiMainDockSpace");

    static bool initLayout = true;
    if (initLayout && !ImGui::DockBuilderGetNode(dockspaceId))
    {
        initLayout = false;
        ImGui::DockBuilderRemoveNode(dockspaceId);
        ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
        ImGui::DockBuilderSetNodeSize(dockspaceId, viewport->WorkSize);

        ImGuiID dockMainId = dockspaceId;
        ImGuiID dockLeftId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Left, 0.03f, nullptr, &dockMainId);
        if (ImGuiDockNode *leftNode = ImGui::DockBuilderGetNode(dockLeftId))
            leftNode->LocalFlags |= ImGuiDockNodeFlags_NoTabBar | static_cast<int>(ImGuiDockNodeFlags_NoResize);

        ImGuiID dockCenterId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Left, 0.25f, nullptr, &dockMainId);
        if (ImGuiDockNode *centerNode = ImGui::DockBuilderGetNode(dockCenterId))
            centerNode->LocalFlags |= ImGuiDockNodeFlags_NoTabBar;

        ImGuiID dockBottomResultId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Down, 0.333f, nullptr, &dockMainId);
        std::ignore = dockBottomResultId;

        if (ImGuiDockNode *mainNode = ImGui::DockBuilderGetNode(dockMainId))
            mainNode->LocalFlags |= ImGuiDockNodeFlags_NoTabBar;

        ImGuiID dockBottomId = ImGui::DockBuilderSplitNode(dockMainId, ImGuiDir_Down, 0.25f, nullptr, &dockMainId);

        ImGui::DockBuilderDockWindow("Outils", dockLeftId);
        ImGui::DockBuilderDockWindow("Panneau de Contrôle", dockCenterId);
        ImGui::DockBuilderDockWindow("Espace de Travail###MainWorkspacePanel", dockMainId);
        ImGui::DockBuilderDockWindow("Console & Journaux d'Exécution###ConsoleBottomPanel", dockBottomId);
        ImGui::DockBuilderDockWindow("Résultat du Graphe Visuel###ResultsBottomPanel", dockBottomId);
        ImGui::DockBuilderDockWindow("Assistant IA (Ollama)###AiAssistantBottomPanel", dockBottomId);

        ImGui::DockBuilderFinish(dockspaceId);
    }

    // Keep the activity rail narrow even when the previous dock layout was
    // restored from ImGui's ini file.
    if (ImGuiDockNode *rootNode = ImGui::DockBuilderGetNode(dockspaceId);
        rootNode && rootNode->SplitAxis == ImGuiAxis_X && rootNode->ChildNodes[0])
    {
        ImGuiDockNode *activityNode = rootNode->ChildNodes[0];
        activityNode->SizeRef.x = std::max(64.0f, viewport->WorkSize.x * 0.024f);
    }

    ImGuiIO &io = ImGui::GetIO();
    ImFont *dockTabFont = (io.Fonts->Fonts.Size > 2) ? io.Fonts->Fonts[2] : nullptr;
    if (dockTabFont)
        ImGui::PushFont(dockTabFont);
    ImGui::DockSpace(dockspaceId, ImVec2(0.0f, 0.0f), ImGuiDockNodeFlags_None);

    // Docking tab labels are submitted internally by DockSpace(), so redraw the
    // selected lower-panel label in latte after the dockspace has rendered it.
    if (m_consoleDockId != 0 && dockTabFont)
    {
        if (ImGuiDockNode *dockNode = ImGui::DockBuilderGetNode(m_consoleDockId); dockNode && dockNode->TabBar)
        {
            ImGuiTabBar *tabBar = dockNode->TabBar;
            for (ImGuiTabItem &tab : tabBar->Tabs)
            {
                if (tab.ID != tabBar->SelectedTabId || !tab.Window)
                    continue;

                const char *label = tab.Window->Name;
                const char *labelEnd = label;
                while (labelEnd[0] && !(labelEnd[0] == '#' && labelEnd[1] == '#'))
                    ++labelEnd;

                const ImVec2 tabPos = ImGui::TabBarGetTabPos(tabBar, &tab);
                const ImVec2 textMin(tabPos.x + tabBar->FramePadding.x, tabPos.y + tabBar->FramePadding.y);
                const ImVec2 textMax(tabPos.x + tab.Width - tabBar->FramePadding.x,
                                     tabPos.y + tabBar->BarRect.GetHeight());
                ImGui::PushStyleColor(ImGuiCol_Text, dizui::icons::Latte);
                ImGui::RenderTextEllipsis(ImGui::GetForegroundDrawList(), textMin, textMax, textMax.x,
                                          label, labelEnd, nullptr);
                ImGui::PopStyleColor();
            }
        }
    }
    if (dockTabFont)
        ImGui::PopFont();
    ImGui::End();
}

void Application::formatSqlEditorBuffer()
{
    std::string formatted = dizui::sql::formatRawSqlQuery(std::string(m_rawSqlEditorBuf.data()));
    std::snprintf(m_rawSqlEditorBuf.data(), m_rawSqlEditorBuf.size(), "%s", formatted.c_str());
    addConsoleLog(tr("edit_menu.log_formatted"), LogLevel::Info);
}

void Application::copyCompiledSqlToClipboard()
{
    std::string compiledSql = dizui::sql::formatRawSqlQuery(compileVisualGraphToSelectQuery().toSQL());
    ImGui::SetClipboardText(compiledSql.c_str());
    addConsoleLog(tr("edit_menu.log_copied_clipboard"), LogLevel::Info);
}

void Application::copySqlEditorSelectionToClipboard()
{
    const std::string sql(m_rawSqlEditorBuf.data());
    const int start = std::clamp(std::min(m_sqlEditorSelectionStart, m_sqlEditorSelectionEnd), 0,
                                 static_cast<int>(sql.size()));
    const int end = std::clamp(std::max(m_sqlEditorSelectionStart, m_sqlEditorSelectionEnd), 0,
                               static_cast<int>(sql.size()));
    if (start >= end)
        return;
    const std::string selected = sql.substr(static_cast<size_t>(start), static_cast<size_t>(end - start));
    ImGui::SetClipboardText(selected.c_str());
}

void Application::syncCompiledSqlToEditor()
{
    std::string compiledSql = dizui::sql::formatRawSqlQuery(compileVisualGraphToSelectQuery().toSQL());
    std::snprintf(m_rawSqlEditorBuf.data(), m_rawSqlEditorBuf.size(), "%s", compiledSql.c_str());
    addConsoleLog(tr("cte_stack.log_sql_copied"), LogLevel::Info);
}

void Application::handleGlobalShortcuts()
{
    ImGuiIO &io = ImGui::GetIO();
    bool historyModifier = io.KeyCtrl;
#ifdef __APPLE__
    historyModifier = io.KeySuper;
#endif
    if (historyModifier && !io.WantTextInput)
    {
        if (ImGui::IsKeyPressed(ImGuiKey_Z, false))
        {
            if (io.KeyShift)
                redoProjectHistory();
            else
                undoProjectHistory();
            return;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Y, false))
        {
            redoProjectHistory();
            return;
        }
    }

    if (!io.KeyCtrl || !io.KeyShift)
        return;

    if (ImGui::IsKeyPressed(ImGuiKey_F, false) && m_rawSqlEditorBuf[0] != '\0')
        formatSqlEditorBuffer();
    else if (ImGui::IsKeyPressed(ImGuiKey_C, false) && !m_visualQueryNodes.empty())
        copyCompiledSqlToClipboard();
    else if (ImGui::IsKeyPressed(ImGuiKey_S, false) && !m_visualQueryNodes.empty())
        syncCompiledSqlToEditor();
}

void Application::renderLeftSidebar()
{
    renderActivityBar();
    renderProjectExplorerTree();
}

void Application::renderActivityBar()
{
    ImGuiWindowFlags toolbarFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoMove;
    const float maxRailWidth = std::max(64.0f, ImGui::GetMainViewport()->Size.x * 0.024f);
    ImGui::SetNextWindowSizeConstraints(ImVec2(64.0f, 0.0f),
                                        ImVec2(maxRailWidth, ImGui::GetMainViewport()->Size.y));
    ImGui::Begin("Outils", nullptr, toolbarFlags);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.25f, 0.25f, 0.25f, 0.40f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.35f, 0.35f, 0.35f, 0.60f));

    auto drawToolbarButton = [&](const char *icon, const char *tooltip, ActiveTab tabTarget)
    {
        if (m_currentTab == tabTarget)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.20f, 0.20f, 0.80f));
        else
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

        const std::string iconId = "##ActivityIcon" + std::to_string(static_cast<int>(tabTarget));
        const float buttonWidth = 48.0f;
        const float contentWidth = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (contentWidth - buttonWidth) * 0.5f));
        if (dizui::icons::button(icon, "", iconId.c_str(), ImVec2(48, 48), 1.35f))
            m_currentTab = tabTarget;
        ImGui::SetItemTooltip("%s", tooltip);
        ImGui::PopStyleColor();
    };

    drawToolbarButton(ICON_LC_BLOCKS, tr("activity.project"), ActiveTab::Project);
    ImGui::Spacing();
    drawToolbarButton(ICON_LC_SEARCH, tr("activity.search"), ActiveTab::Search);
    ImGui::Spacing();
    drawToolbarButton(ICON_LC_GIT_BRANCH, tr("activity.git"), ActiveTab::Git);
    ImGui::Spacing();
    drawToolbarButton(ICON_LC_BOX, tr("activity.package"), ActiveTab::Package);
    ImGui::Spacing();
    drawToolbarButton(ICON_LC_SETTINGS, tr("activity.settings"), ActiveTab::Settings);
    ImGui::PopStyleColor(2);
    ImGui::End();
}

void Application::renderMainContentZone()
{
    ImGuiWindowFlags workspaceFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoMove;
    std::string workspaceTitle = std::string(tr("panel.workspace")) + "###MainWorkspacePanel";
    ImGui::Begin(workspaceTitle.c_str(), nullptr, workspaceFlags);

    ImGuiWindow *currentWin = ImGui::GetCurrentWindow();
    if (currentWin && currentWin->DockNode)
        currentWin->DockNode->LocalFlags |= ImGuiDockNodeFlags_NoTabBar;

    bool isQueryVisualActive = false;

    if (ImGui::BeginTabBar("DesignerTabBar", ImGuiTabBarFlags_None))
    {
        ImGuiIO &io = ImGui::GetIO();
        ImFont *tabTitleFont = (io.Fonts->Fonts.Size > 2) ? io.Fonts->Fonts[2] : nullptr;
        auto beginTabItem = [&](const char *glyph, const char *label, const char *id)
        {
            const std::string fullLabel = std::string("   ") + label + id;
            ImGuiTabBar *tabBar = ImGui::GetCurrentTabBar();
            const bool selected = tabBar && tabBar->SelectedTabId == ImGui::GetCurrentWindow()->GetID(fullLabel.c_str());
            if (tabTitleFont)
                ImGui::PushFont(tabTitleFont);
            if (selected)
                ImGui::PushStyleColor(ImGuiCol_Text, dizui::icons::Latte);
            const bool isOpen = dizui::icons::beginTabItem(glyph, label, id);
            if (selected)
                ImGui::PopStyleColor();
            if (tabTitleFont)
                ImGui::PopFont();
            return isOpen;
        };

        if (beginTabItem(ICON_LC_ACTIVITY, tr("tab.workflow_designer"), "###TabWorkflow"))
        {
            if (ImGui::IsItemActivated())
            {
                m_showConsolePanel = true;
                ImGui::SetWindowFocus("###ConsoleBottomPanel");
            }
            renderWorkflowEditor();
            ImGui::EndTabItem();
        }

        if (beginTabItem(ICON_LC_SEARCH, tr("tab.query_visual_designer"), "###TabQueryVisual"))
        {
            isQueryVisualActive = true;
            if (ImGui::IsItemActivated())
                m_focusQueryResultsTab = true;
            renderQueryEditor();
            ImGui::EndTabItem();
        }

        if (beginTabItem(ICON_LC_BOX, tr("tab.query_text_editor"), "###TabQueryText"))
        {
            isQueryVisualActive = true;
            if (ImGui::IsItemActivated())
                m_focusQueryResultsTab = true;
            renderQueryTextEditor();
            ImGui::EndTabItem();
        }

        if (beginTabItem(ICON_LC_LAYERS, tr("tab.cte_pipeline"), "###TabCtePipeline"))
        {
            isQueryVisualActive = true;
            if (ImGui::IsItemActivated())
                m_focusQueryResultsTab = true;
            renderCteStackEditor();
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    m_showQueryResultsPanel = isQueryVisualActive;
    ImGui::End();
}

void Application::renderGlobalModals()
{
    renderReverseEngineeringModal();
    renderCreateTaskModal();
    renderSaveProjectAsModal();
    renderOpenProjectModal();
    renderRenameModals();
    renderConnectionModals();
    renderTaskManagementModals();
    renderQueryInspectAndDeleteModals();
    renderCtePreviewModal();
}

void Application::renderStatusBar()
{
    ImGuiViewport *viewport = ImGui::GetMainViewport();
    float barHeight = ImGui::GetFrameHeight() + 8.0f;
    ImGuiWindowFlags barFlags = ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;

    const bool customTitleBar = m_windowManager->usesCustomTitleBar();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, customTitleBar ? 0.0f : 1.0f);
    if (customTitleBar)
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    if (ImGui::BeginViewportSideBar("##DizuiStatusBar", viewport, ImGuiDir_Down, barHeight, barFlags))
    {
        if (customTitleBar)
        {
            // BeginViewportSideBar positions within the work area. On the
            // undecorated Wayland window that area can stop short of the
            // actual bottom edge, leaving a visible strip below the status bar.
            ImGui::SetWindowPos(ImVec2(viewport->Pos.x,
                                       viewport->Pos.y + viewport->Size.y - barHeight),
                                ImGuiCond_Always);
            ImGui::SetWindowSize(ImVec2(viewport->Size.x, barHeight), ImGuiCond_Always);
        }

        if (ImGui::BeginMenuBar())
        {
            dizui::icons::drawDisabledIconLabel(ICON_LC_ACTIVITY, tr("status.connected_tool"));
            ImGui::SameLine();
            ImGui::TextDisabled(": %s | %s : %s | %s : %d %s",
                                m_selectedGateway.empty() ? tr("status.none") : m_selectedGateway.c_str(),
                                tr("status.environment"),
                                m_selectedContext.empty() ? tr("status.none") : m_selectedContext.c_str(),
                                tr("status.graph"), static_cast<int>(m_visualQueryNodes.size()), tr("status.active_nodes"));

            float checkWidth = 115.0f;
            float avail = ImGui::GetContentRegionAvail().x;
            if (avail > checkWidth)
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail - checkWidth);

            if (dizui::icons::checkbox(ICON_LC_TERMINAL, tr("status.console"), "###StatusBarConsoleCheck", &m_showConsolePanel) && m_showConsolePanel)
                ImGui::SetWindowFocus("Console & Journaux d'Exécution###ConsoleBottomPanel");

            ImGui::EndMenuBar();
        }
        ImGui::End();
    }
    ImGui::PopStyleVar(customTitleBar ? 2 : 1);
}
