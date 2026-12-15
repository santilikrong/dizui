#include "Application.hpp"
#include <Localization.hpp>
#include "AboutModal.hpp"
#include "SqlEditorHelpers.hpp"
#include <imgui.h>
#include <imgui_internal.h>
#include <GLFW/glfw3.h>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <cppsqlx/task.hpp>
#include <cppsqlx/job.hpp>
#include <cppsqlx/workflow.hpp>
#include <cppsqlx/logger.hpp>
#include <iostream>
#include <fstream>
#include <cppsqlx/sqlliterals.hpp>
#include <cppsqlx/sqljoinexpressionbuilder.hpp>
#include <cppsqlx/selectquery.hpp>
#include <cppsqlx/statement.hpp>
#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iomanip>
#include <span>
#include <sstream>
#include <unordered_set>

#include <log4cxx/appenderskeleton.h>
#include <log4cxx/spi/loggingevent.h>

using namespace cppsqlx::literals;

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

    template <size_t N>
    void copyStringToBuffer(char (&dst)[N], const std::string &src)
    {
        std::snprintf(dst, N, "%s", src.c_str());
    }

    template <size_t N>
    void renderSimpleRenameModal(
        const char *titleKey,
        const char *popupId,
        const char *labelKey,
        const char *inputId,
        bool &showModal,
        char (&buf)[N],
        float confirmWidth,
        const std::function<void(const std::string &)> &onConfirm,
        const std::function<void()> &onCancel = {})
    {
        std::string modalTitle = std::string(tr(titleKey)) + popupId;
        if (showModal)
            ImGui::OpenPopup(modalTitle.c_str());

        ImGui::SetNextWindowSize(ImVec2(400.0f, 150.0f), ImGuiCond_Once);
        if (!ImGui::BeginPopupModal(modalTitle.c_str(), &showModal, ImGuiWindowFlags_NoResize))
            return;

        ImGui::Text("%s", tr(labelKey));
        ImGui::SetNextItemWidth(-1.0f);
        bool enterPressed = ImGui::InputText(inputId, buf, N, ImGuiInputTextFlags_EnterReturnsTrue);
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        float availX = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(availX - 210.0f);

        std::string cancelBtnLabel = std::string(tr("btn.cancel")) + "##Cancel_" + inputId;
        if (ImGui::Button(cancelBtnLabel.c_str(), ImVec2(95.0f, 0.0f)))
        {
            if (onCancel)
                onCancel();
            showModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();

        bool isValid = (std::strlen(buf) > 0);
        if (!isValid)
            ImGui::BeginDisabled();

        std::string confirmBtnLabel = std::string(tr("btn.confirm")) + "##Confirm_" + inputId;
        if (ImGui::Button(confirmBtnLabel.c_str(), ImVec2(confirmWidth, 0.0f)) || (enterPressed && isValid))
        {
            onConfirm(std::string(buf));
            showModal = false;
            ImGui::CloseCurrentPopup();
        }

        if (!isValid)
            ImGui::EndDisabled();

        ImGui::EndPopup();
    }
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
            {
                mockGateway.registerEnvironment(name, physConn);
            }
            m_activeProject->logicalConnections().insert_or_assign("Finance_DB_Gateway", std::move(mockGateway));
        }
    }

    if (!m_activeProject)
    {
        createNewProject("Nouveau_Projet");
    }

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
            copyStringToBuffer(m_projectFileNameBuf, p.filename().string());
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

    bool hasRawSql = (m_rawSqlEditorBuf[0] != '\0');
    bool hasVisualNodes = !m_visualQueryNodes.empty();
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

    bool isFr = (Localization::instance().currentLanguage() == AppLanguage::FR);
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

void Application::renderReverseTablesPanel(cppsqlx::DatabaseMetadata &metaDiscover, float panelHeight)
{
    ImGui::BeginChild("LeftDiscoveryPanel", ImVec2(280.0f, panelHeight), true);

    if (ImGui::BeginCombo("##SchemaSelector", m_reverseSelectedSchema.c_str()))
    {
        for (const auto &sch : m_cachedSchemas)
        {
            if (ImGui::Selectable(sch.c_str(), m_reverseSelectedSchema == sch))
            {
                m_reverseSelectedSchema = sch;
                m_reverseSelectedObject.clear();
                m_reverseCheckedObjects.clear();
                m_cachedTables.clear();
                m_cachedStructure.clear();
            }
        }
        ImGui::EndCombo();
    }

    if (m_cachedTables.empty())
    {
        if (auto tablesRes = metaDiscover.getTables(m_reverseSelectedSchema))
            m_cachedTables = std::move(*tablesRes);
    }

    static char tableFilterBuf[128] = "";
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##TableSearchFilter", tr("reverse.filter_hint"), tableFilterBuf, IM_ARRAYSIZE(tableFilterBuf));
    ImGui::Spacing();

    std::vector<const std::string *> filteredTables;
    filteredTables.reserve(m_cachedTables.size());
    std::string filterStr(tableFilterBuf);
    std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(), ::tolower);

    for (const auto &tbl : m_cachedTables)
    {
        if (filterStr.empty())
        {
            filteredTables.push_back(&tbl);
            continue;
        }
        std::string lowerTbl = tbl;
        std::transform(lowerTbl.begin(), lowerTbl.end(), lowerTbl.begin(), ::tolower);
        if (lowerTbl.find(filterStr) != std::string::npos)
            filteredTables.push_back(&tbl);
    }

    if (ImGui::SmallButton(tr("reverse.btn_select_all")))
    {
        for (const std::string *tblPtr : filteredTables)
            m_reverseCheckedObjects.insert(*tblPtr);
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(tr("reverse.btn_deselect_all")))
    {
        for (const std::string *tblPtr : filteredTables)
            m_reverseCheckedObjects.erase(*tblPtr);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(%zu)", m_reverseCheckedObjects.size());
    ImGui::Spacing();

    std::string tablesNodeLabel = std::string(tr("reverse.tables_node")) + "###ReverseTablesNode";
    if (dizui::icons::treeNodeEx(tablesNodeLabel.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(filteredTables.size()));
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                const std::string &tbl = *filteredTables[row];
                ImGui::PushID(row);

                bool isChecked = m_reverseCheckedObjects.contains(tbl);
                if (ImGui::Checkbox("##chk_tbl", &isChecked))
                {
                    if (isChecked)
                        m_reverseCheckedObjects.insert(tbl);
                    else
                        m_reverseCheckedObjects.erase(tbl);
                }

                ImGui::SameLine();
                if (ImGui::Selectable(tbl.c_str(), m_reverseSelectedObject == tbl))
                {
                    m_reverseSelectedObject = tbl;
                    if (auto structRes = metaDiscover.getTableStructure(m_reverseSelectedObject, m_reverseSelectedSchema))
                        m_cachedStructure = std::move(*structRes);
                }
                ImGui::PopID();
            }
        }
        clipper.End();
        ImGui::TreePop();
    }

    ImGui::EndChild();
}

void Application::renderReverseStructurePanel(float panelHeight)
{
    ImGui::BeginChild("RightStructurePanel", ImVec2(0.0f, panelHeight), true);

    if (!m_reverseSelectedObject.empty() && ImGui::BeginTable("MetadataColumnsTable", 4, ImGuiTableFlags_Borders | ImGuiTableFlags_Resizable))
    {
        ImGui::TableSetupColumn(tr("reverse.col_name"));
        ImGui::TableSetupColumn(tr("reverse.col_type"));
        ImGui::TableSetupColumn(tr("reverse.col_null"));
        ImGui::TableSetupColumn(tr("reverse.col_pk"));
        ImGui::TableHeadersRow();

        for (const auto &col : m_cachedStructure)
        {
            ImGui::TableNextRow();
            ImGui::TableSetColumnIndex(0);
            ImGui::Text("%s", col.name.c_str());
            ImGui::TableSetColumnIndex(1);
            ImGui::Text("%s", col.dataType.c_str());
            ImGui::TableSetColumnIndex(2);
            ImGui::Text("%s", col.isNullable ? tr("common.yes") : tr("common.no"));
            ImGui::TableSetColumnIndex(3);
            ImGui::Text("%s", col.isPrimaryKey ? "[PK]" : "-");
        }
        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void Application::renderReverseEngineeringModal()
{
    std::string modalTitle = std::string(tr("reverse.modal_title")) + "###ReverseEngModal";
    if (m_showReverseModal)
        ImGui::OpenPopup(modalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(900.0f, 550.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(650.0f, 400.0f), ImVec2(1920.0f, 1080.0f));

    if (!ImGui::BeginPopupModal(modalTitle.c_str(), &m_showReverseModal, ImGuiWindowFlags_None))
        return;

    static std::string lastGateway;
    static std::string lastEnv;
    using PgConnectionPtr = std::shared_ptr<cppsqlx::Connection>;
    static PgConnectionPtr modalConn;

    if (!modalConn || lastGateway != m_selectedGateway || lastEnv != m_selectedContext)
    {
        lastGateway = m_selectedGateway;
        lastEnv = m_selectedContext;
        modalConn.reset();

        m_cachedSchemas.clear();
        m_cachedTables.clear();
        m_cachedStructure.clear();
        m_reverseSelectedObject.clear();

        if (m_activeProject && m_activeProject->logicalConnections().contains(m_selectedGateway))
        {
            const auto &gateway = m_activeProject->logicalConnections().at(m_selectedGateway);
            if (gateway.environments().contains(m_selectedContext))
            {
                const auto &phys = gateway.environments().at(m_selectedContext);
                modalConn = std::make_shared<cppsqlx::Connection>(phys.toConnectionString());
                std::ignore = modalConn->connect();
            }
        }
    }

    if (!modalConn || !modalConn->isConnected())
    {
        ImGui::TextColored(ImVec4(0.9f, 0.3f, 0.3f, 1.0f), "%s", tr("reverse.conn_error"));
        if (ImGui::Button(tr("btn.close")))
        {
            m_showReverseModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
        return;
    }

    cppsqlx::DatabaseMetadata metaDiscover(modalConn);
    if (m_cachedSchemas.empty())
    {
        if (auto schemaRes = metaDiscover.getSchemas())
            m_cachedSchemas = std::move(*schemaRes);
    }

    float childPanelHeight = ImMax(150.0f, ImGui::GetContentRegionAvail().y - 45.0f);
    renderReverseTablesPanel(metaDiscover, childPanelHeight);
    ImGui::SameLine();
    renderReverseStructurePanel(childPanelHeight);

    ImGui::Separator();

    std::vector<std::string> targetsToImport(m_reverseCheckedObjects.begin(), m_reverseCheckedObjects.end());
    if (targetsToImport.empty() && !m_reverseSelectedObject.empty())
        targetsToImport.push_back(m_reverseSelectedObject);

    bool canImport = (!targetsToImport.empty() && m_activeProject != nullptr);
    if (!canImport)
        ImGui::BeginDisabled();

    std::string importLabel = std::string(tr("reverse.btn_import")) +
                              " (" + std::to_string(targetsToImport.size()) + ")###ImportReverseBtn";
    if (ImGui::Button(importLabel.c_str()))
    {
        cppsqlx::DatasetFactory factory;
        int importedCount = 0;
        auto historyBefore = captureProjectHistorySnapshot();

        for (const auto &tblName : targetsToImport)
        {
            if (auto datasetRes = factory.createFromDatabase(*modalConn, tblName, m_reverseSelectedSchema))
            {
                m_activeProject->addDataset(std::move(datasetRes.value()));
                ++importedCount;
            }
        }

        if (importedCount > 0)
            recordProjectHistoryAction(tr("history.import_datasets"), std::move(historyBefore));

        addConsoleLog(std::to_string(importedCount) + " " + tr("reverse.log_imported_count"), LogLevel::Success);
        m_reverseCheckedObjects.clear();
        m_showReverseModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!canImport)
        ImGui::EndDisabled();

    ImGui::SameLine();
    if (ImGui::Button(tr("btn.cancel")))
    {
        m_reverseCheckedObjects.clear();
        m_showReverseModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Application::renderTaskStepBuilderPanel(float panelWidth, float panelHeight)
{
    ImGui::BeginChild("LeftStepFormPanel", ImVec2(panelWidth, panelHeight), true);
    ImGui::TextColored(ImVec4(0.55f, 0.35f, 0.9f, 1.0f), "%s", tr("task.build_step_header"));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("%s", tr("task.step_index_label"));
    ImGui::SetNextItemWidth(120.0f);
    ImGui::InputInt("##StepIndexInput", &m_currentStepIndex, 1, 1);
    if (m_currentStepIndex < 1)
        m_currentStepIndex = 1;

    ImGui::Spacing();
    ImGui::Text("%s", tr("task.target_name_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##StepNameInput", m_newTaskStepNameBuf, IM_ARRAYSIZE(m_newTaskStepNameBuf));

    ImGui::Spacing();
    ImGui::Text("%s", tr("task.target_type_label"));
    ImGui::SetNextItemWidth(-1.0f);
    const char *targetTypesLabels[] = {
        tr("task.target_table"),
        tr("task.target_view"),
        tr("task.target_temp_table"),
        tr("task.target_subquery")};

    if (ImGui::BeginCombo("##TargetTypeComboSelector", targetTypesLabels[m_selectedTargetTypeIndex]))
    {
        for (int i = 0; i < 4; ++i)
        {
            if (ImGui::Selectable(targetTypesLabels[i], m_selectedTargetTypeIndex == i))
                m_selectedTargetTypeIndex = i;
        }
        ImGui::EndCombo();
    }

    static bool s_truncateBeforeInsert = false;
    if (m_selectedTargetTypeIndex == 0)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", tr("task.write_strategy_label"));
        ImGui::RadioButton(tr("task.strategy_ctas"), &m_tableOperationMode, 0);
        ImGui::SameLine();
        ImGui::RadioButton(tr("task.strategy_insert"), &m_tableOperationMode, 1);

        if (m_tableOperationMode == 1)
        {
            ImGui::Checkbox(tr("task.truncate_before_insert"), &s_truncateBeforeInsert);
        }
        else
        {
            s_truncateBeforeInsert = false;
        }
        ImGui::Spacing();
    }
    else
    {
        s_truncateBeforeInsert = false;
    }

    ImGui::Spacing();
    ImGui::Text("%s", tr("task.select_query_label"));
    ImGui::SetNextItemWidth(-1.0f);
    std::string comboPreview = tr("task.select_query_placeholder");
    if (m_selectedQueryIndexForTask >= 0 && m_selectedQueryIndexForTask < static_cast<int>(m_savedQueries.size()))
        comboPreview = m_savedQueries[m_selectedQueryIndexForTask].name;

    if (ImGui::BeginCombo("##TaskQuerySelectorCombo", comboPreview.c_str()))
    {
        for (int i = 0; i < static_cast<int>(m_savedQueries.size()); ++i)
        {
            if (ImGui::Selectable(m_savedQueries[i].name.c_str(), m_selectedQueryIndexForTask == i))
                m_selectedQueryIndexForTask = i;
        }
        ImGui::EndCombo();
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    bool isStepValid = (std::strlen(m_newTaskStepNameBuf) > 0) && (m_selectedQueryIndexForTask >= 0);
    if (!isStepValid)
        ImGui::BeginDisabled();

    if (dizui::icons::button(ICON_LC_PLUS_CIRCLE, tr("task.btn_add_step"), "###AddTaskStep", ImVec2(-1.0f, 30.0f)))
    {
        cppsqlx::UnitSelect currentUnit;
        currentUnit.name = m_newTaskStepNameBuf;
        currentUnit.quoted = false;
        cppsqlx::SelectQuery targetSelect;

        if (m_selectedQueryIndexForTask >= 0 && m_selectedQueryIndexForTask < static_cast<int>(m_savedQueries.size()))
        {
            const auto &selectedQuery = m_savedQueries[m_selectedQueryIndexForTask];
            currentUnit.parameterVariables = selectedQuery.parameterNames;
            if (!selectedQuery.compiledSelectJson.is_null() && !selectedQuery.compiledSelectJson.empty())
            {
                if (auto selRes = cppsqlx::SelectQuery::fromJSON(selectedQuery.compiledSelectJson); selRes.has_value())
                    targetSelect = std::move(selRes.value());
            }
        }

        if (m_selectedTargetTypeIndex == 0)
        {
            if (m_tableOperationMode == 0)
            {
                currentUnit.convertToCTAS(targetSelect);
            }
            else
            {
                if (s_truncateBeforeInsert)
                {
                    cppsqlx::UnitSelect truncateUnit;
                    truncateUnit.name = currentUnit.name;
                    truncateUnit.quoted = currentUnit.quoted;
                    truncateUnit.parameterVariables = currentUnit.parameterVariables;
                    truncateUnit.convertToTruncateTable(false, false);
                    m_workingTaskContext.addStep(m_currentStepIndex, std::move(truncateUnit));
                    ++m_currentStepIndex;
                }
                currentUnit.convertToInsert(targetSelect);
            }
        }
        else
        {
            if (m_selectedTargetTypeIndex == 1)
                currentUnit.targetType = cppsqlx::TargetType::View;
            else if (m_selectedTargetTypeIndex == 2)
                currentUnit.targetType = cppsqlx::TargetType::TemporaryTable;
            else if (m_selectedTargetTypeIndex == 3)
                currentUnit.targetType = cppsqlx::TargetType::SubQuery;
            currentUnit.query = targetSelect;
        }

        m_workingTaskContext.addStep(m_currentStepIndex, std::move(currentUnit));
        std::memset(m_newTaskStepNameBuf, 0, sizeof(m_newTaskStepNameBuf));
        s_truncateBeforeInsert = false;
        ++m_currentStepIndex;
    }

    if (!isStepValid)
        ImGui::EndDisabled();

    ImGui::EndChild();
}

void Application::renderTaskStepsPreviewPanel(float panelWidth, float panelHeight)
{
    ImGui::BeginChild("RightStepListPreviewPanel", ImVec2(panelWidth, panelHeight), true);
    ImGui::TextColored(ImVec4(0.25f, 0.75f, 0.45f, 1.0f), "%s", tr("task.steps_sequence_header"));
    ImGui::Separator();
    ImGui::Spacing();

    if (m_workingTaskContext.steps().empty())
    {
        ImGui::TextDisabled("%s", tr("task.no_steps_hint"));
    }
    else
    {
        for (const auto &[stepId, unit] : m_workingTaskContext.steps())
        {
            ImGui::PushID(stepId);
            const char *typeStr = "SELECT";
            if (std::holds_alternative<cppsqlx::InsertQuery>(unit.query))
                typeStr = "INSERT";
            else if (std::holds_alternative<cppsqlx::CTASQuery>(unit.query))
                typeStr = "CTAS";
            else if (std::holds_alternative<cppsqlx::DropTableQuery>(unit.query))
                typeStr = "DROP";
            else if (std::holds_alternative<cppsqlx::TruncateTableQuery>(unit.query))
                typeStr = "TRUNCATE";

            ImGui::Bullet();
            ImGui::TextColored(ImVec4(0.3f, 0.75f, 1.0f, 1.0f), "%s %d :", tr("task.step_prefix"), stepId);
            ImGui::SameLine();
            ImGui::Text("[%s] -> %s", typeStr, unit.name.c_str());
            ImGui::PopID();
        }
    }
    ImGui::EndChild();
}

void Application::renderCreateTaskModal()
{
    std::string modalTitle = std::string(tr("task.modal_title")) + "###CreateTaskModal";
    if (m_showCreateTaskModal)
        ImGui::OpenPopup(modalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(950.0f, 550.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(750.0f, 400.0f), ImVec2(1920.0f, 1080.0f));

    if (!ImGui::BeginPopupModal(modalTitle.c_str(), &m_showCreateTaskModal, ImGuiWindowFlags_None))
        return;

    dizui::icons::drawIconLabel(ICON_LC_ACTIVITY, tr("task.modal_subtitle"), ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("%s", tr("task.name_label"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(300.0f);
    if (ImGui::InputText("##TaskNameInput", m_newTaskNameBuf, IM_ARRAYSIZE(m_newTaskNameBuf)))
        m_workingTaskContext.setName(m_newTaskNameBuf);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float panelHeight = ImGui::GetContentRegionAvail().y - 45.0f;
    float formPanelWidth = 410.0f;
    float previewPanelWidth = ImGui::GetContentRegionAvail().x - formPanelWidth - ImGui::GetStyle().ItemSpacing.x;

    renderTaskStepBuilderPanel(formPanelWidth, panelHeight);
    ImGui::SameLine();
    renderTaskStepsPreviewPanel(previewPanelWidth, panelHeight);

    ImGui::Separator();
    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 240.0f);

    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_workingTaskContext = cppsqlx::Task();
        m_showCreateTaskModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    bool isTaskReady = (std::strlen(m_newTaskNameBuf) > 0) && (!m_workingTaskContext.steps().empty());
    if (!isTaskReady)
        ImGui::BeginDisabled();

    if (ImGui::Button(tr("task.btn_validate"), ImVec2(130.0f, 0.0f)))
    {
        auto historyBefore = captureProjectHistorySnapshot();
        m_savedTasks.push_back(std::move(m_workingTaskContext));
        recordProjectHistoryAction(tr("history.create_task"), std::move(historyBefore));
        m_workingTaskContext = cppsqlx::Task();
        std::memset(m_newTaskNameBuf, 0, sizeof(m_newTaskNameBuf));
        m_currentStepIndex = 1;
        m_showCreateTaskModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!isTaskReady)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

bool Application::renderProjectDirectoryList(const char *childId, float listHeight, bool allowDoubleClickOpen)
{
    bool loadedViaDoubleClick = false;
    ImGui::BeginChild(childId, ImVec2(-1.0f, listHeight), true);

    std::error_code ec;
    std::vector<std::filesystem::directory_entry> dirs;
    std::vector<std::filesystem::directory_entry> files;
    for (const auto &entry : std::filesystem::directory_iterator(m_browserCurrentDir, ec))
    {
        std::string fname = entry.path().filename().string();
        if (fname.starts_with("."))
            continue;
        if (entry.is_directory(ec))
            dirs.push_back(entry);
        else if (entry.is_regular_file(ec) && entry.path().extension() == ".json")
            files.push_back(entry);
    }

    auto sortByName = [](const auto &a, const auto &b)
    { return a.path().filename() < b.path().filename(); };
    std::sort(dirs.begin(), dirs.end(), sortByName);
    std::sort(files.begin(), files.end(), sortByName);

    for (const auto &dir : dirs)
    {
        std::string label = dir.path().filename().string();
        const std::string rowId = "###FolderRow" + label;
        if (dizui::icons::selectable(ICON_LC_FOLDER_OPEN, label.c_str(), rowId.c_str()))
            m_browserCurrentDir = dir.path();
    }

    for (const auto &file : files)
    {
        std::string fname = file.path().filename().string();
        std::string label = fname;
        const std::string rowId = "###ProjectFileRow" + fname;
        bool isSelected = (fname == std::string(m_projectFileNameBuf));
        ImGuiSelectableFlags flags = allowDoubleClickOpen ? ImGuiSelectableFlags_AllowDoubleClick : ImGuiSelectableFlags_None;

        if (dizui::icons::selectable(ICON_LC_BOX, label.c_str(), rowId.c_str(), isSelected, flags))
        {
            copyStringToBuffer(m_projectFileNameBuf, fname);
            if (allowDoubleClickOpen && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                std::filesystem::path fullPath = m_browserCurrentDir / fname;
                if (loadProjectFromFile(fullPath.string()))
                    loadedViaDoubleClick = true;
            }
        }
    }

    ImGui::EndChild();
    return loadedViaDoubleClick;
}

void Application::renderSaveProjectAsModal()
{
    std::string modalTitle = std::string(tr("save_as.modal_title")) + "###SaveProjectAsModal";
    if (m_showSaveProjectAsModal)
        ImGui::OpenPopup(modalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(640.0f, 440.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(500.0f, 340.0f), ImVec2(1200.0f, 800.0f));

    if (!ImGui::BeginPopupModal(modalTitle.c_str(), &m_showSaveProjectAsModal, ImGuiWindowFlags_None))
        return;

    dizui::icons::drawIconLabel(ICON_LC_FOLDER_OPEN, tr("save_as.subtitle"), ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Button(tr("browser.parent_dir")))
    {
        if (m_browserCurrentDir.has_parent_path())
            m_browserCurrentDir = m_browserCurrentDir.parent_path();
    }
    ImGui::SameLine();
    if (dizui::icons::button(ICON_LC_PLUS_CIRCLE, tr("browser.new_folder"), "###BrowserNewFolder", ImVec2(0.0f, 0.0f)))
    {
        m_showNewFolderInput = !m_showNewFolderInput;
        std::memset(m_newFolderNameBuf, 0, sizeof(m_newFolderNameBuf));
    }

    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("browser.current_dir"));
    ImGui::SameLine();
    ImGui::TextWrapped("%s", m_browserCurrentDir.string().c_str());

    if (m_showNewFolderInput)
    {
        ImGui::Spacing();
        ImGui::SetNextItemWidth(280.0f);
        ImGui::InputTextWithHint("##NewFolderName", tr("browser.new_folder_hint"), m_newFolderNameBuf, IM_ARRAYSIZE(m_newFolderNameBuf));
        ImGui::SameLine();
        if (ImGui::Button(tr("btn.create")) && std::strlen(m_newFolderNameBuf) > 0)
        {
            std::error_code ec;
            std::filesystem::path targetNewDir = m_browserCurrentDir / m_newFolderNameBuf;
            if (std::filesystem::create_directories(targetNewDir, ec))
            {
                m_browserCurrentDir = targetNewDir;
                m_showNewFolderInput = false;
                std::memset(m_newFolderNameBuf, 0, sizeof(m_newFolderNameBuf));
            }
        }
        ImGui::SameLine();
        if (ImGui::Button((std::string(tr("btn.cancel")) + "##CancelDir").c_str()))
            m_showNewFolderInput = false;
    }

    ImGui::Spacing();
    float listHeight = ImGui::GetContentRegionAvail().y - 85.0f;
    renderProjectDirectoryList("DirectoryBrowserList", listHeight, false);

    ImGui::Spacing();
    ImGui::AlignTextToFramePadding();
    ImGui::Text("%s", tr("browser.file_name"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##ProjectFileNameInput", m_projectFileNameBuf, IM_ARRAYSIZE(m_projectFileNameBuf));

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);
    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_showSaveProjectAsModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    bool isNameValid = (std::strlen(m_projectFileNameBuf) > 0);
    if (!isNameValid)
        ImGui::BeginDisabled();

    if (ImGui::Button(tr("btn.save"), ImVec2(120.0f, 0.0f)))
    {
        std::string fileName(m_projectFileNameBuf);
        if (fileName.find(".json") == std::string::npos)
            fileName += ".json";
        std::filesystem::path fullTargetPath = m_browserCurrentDir / fileName;
        if (saveProjectToFile(fullTargetPath.string()))
        {
            m_showSaveProjectAsModal = false;
            ImGui::CloseCurrentPopup();
        }
    }

    if (!isNameValid)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderOpenProjectModal()
{
    std::string modalTitle = std::string(tr("open_project.modal_title")) + "###OpenProjectModal";
    if (m_showOpenProjectModal)
        ImGui::OpenPopup(modalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(740.0f, 520.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(500.0f, 320.0f), ImVec2(1200.0f, 800.0f));

    if (!ImGui::BeginPopupModal(modalTitle.c_str(), &m_showOpenProjectModal, ImGuiWindowFlags_None))
        return;

    dizui::icons::drawIconLabel(ICON_LC_FOLDER_OPEN, tr("open_project.subtitle"), ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    if (ImGui::Button(tr("browser.parent_dir")))
    {
        if (m_browserCurrentDir.has_parent_path())
            m_browserCurrentDir = m_browserCurrentDir.parent_path();
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", tr("browser.current_dir"));
    ImGui::SameLine();
    ImGui::TextWrapped("%s", m_browserCurrentDir.string().c_str());
    ImGui::Spacing();

    float listHeight = ImGui::GetContentRegionAvail().y - 75.0f;
    if (renderProjectDirectoryList("OpenProjectBrowserList", listHeight, true))
    {
        m_showOpenProjectModal = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("open_project.selected_file"));
    ImGui::SameLine();
    ImGui::Text("%s", std::strlen(m_projectFileNameBuf) > 0 ? m_projectFileNameBuf : tr("common.none"));
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);
    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_showOpenProjectModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    bool canOpen = (std::strlen(m_projectFileNameBuf) > 0);
    if (!canOpen)
        ImGui::BeginDisabled();

    if (ImGui::Button(tr("btn.open"), ImVec2(120.0f, 0.0f)))
    {
        std::filesystem::path fullPath = m_browserCurrentDir / std::string(m_projectFileNameBuf);
        if (loadProjectFromFile(fullPath.string()))
        {
            m_showOpenProjectModal = false;
            ImGui::CloseCurrentPopup();
        }
    }

    if (!canOpen)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderRenameModals()
{
    renderSimpleRenameModal(
        "rename.query_modal_title",
        "###RenameQueryModal",
        "rename.query_label",
        "##RenameQueryInput",
        m_showRenameQueryModal,
        m_renameQueryBuf,
        110.0f,
        [this](const std::string &newName)
        {
            if (m_renamingQueryIndex >= 0 && m_renamingQueryIndex < static_cast<int>(m_savedQueries.size()))
            {
                std::string oldName = m_savedQueries[m_renamingQueryIndex].name;
                if (!newName.empty() && oldName != newName)
                {
                    auto historyBefore = captureProjectHistorySnapshot();
                    m_savedQueries[m_renamingQueryIndex].name = newName;
                    for (auto &vNode : m_visualQueryNodes)
                    {
                        if (vNode.isCTE && vNode.datasetName == oldName)
                            vNode.datasetName = newName;
                    }
                    recordProjectHistoryAction(tr("history.rename_query"), std::move(historyBefore));
                }
            }
            m_renamingQueryIndex = -1;
        },
        [this]()
        { m_renamingQueryIndex = -1; });

    renderSimpleRenameModal(
        "rename.workflow_modal_title",
        "###RenameWorkflowModal",
        "rename.workflow_label",
        "##RenameWorkflowInput",
        m_showRenameWorkflowModal,
        m_renameWorkflowBuf,
        105.0f,
        [this](const std::string &newName)
        {
            if (m_renamingWorkflowIndex >= 0 && m_renamingWorkflowIndex < static_cast<int>(m_savedWorkflows.size()))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                auto &wf = m_savedWorkflows[m_renamingWorkflowIndex];
                wf.name = newName;
                try
                {
                    nlohmann::json j = nlohmann::json::parse(wf.jsonPreview);
                    if (j.contains("workflow"))
                        j["workflow"]["name"] = newName;
                    else
                        j["name"] = newName;
                    wf.jsonPreview = j.dump(4);
                }
                catch (...)
                {
                }
                recordProjectHistoryAction(tr("history.rename_workflow"), std::move(historyBefore));
            }
            m_renamingWorkflowIndex = -1;
        },
        [this]()
        { m_renamingWorkflowIndex = -1; });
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

void Application::renderPhysicalConnectionModal()
{
    std::string physModalTitle = std::string(tr("conn.phys_modal_title")) + "###PhysConnModal";
    if (m_showPhysConnModal)
        ImGui::OpenPopup(physModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(580.0f, 480.0f), ImGuiCond_Once);
    if (!ImGui::BeginPopupModal(physModalTitle.c_str(), &m_showPhysConnModal, ImGuiWindowFlags_NoResize))
        return;

    dizui::icons::drawIconLabel(ICON_LC_SERVER,
                                m_isEditingPhysConn ? tr("conn.phys_edit_subtitle") : tr("conn.phys_new_subtitle"),
                                ImVec4(0.35f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("%s", tr("conn.phys_name_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##PhysName", tr("conn.phys_name_hint"), m_physConnNameBuf, IM_ARRAYSIZE(m_physConnNameBuf));
    ImGui::Spacing();

    ImGui::BeginGroup();
    ImGui::Text("%s", tr("conn.host_label"));
    ImGui::SetNextItemWidth(310.0f);
    ImGui::InputText("##PhysHost", m_physConnHostBuf, IM_ARRAYSIZE(m_physConnHostBuf));
    ImGui::EndGroup();

    ImGui::SameLine();

    ImGui::BeginGroup();
    ImGui::Text("%s", tr("conn.port_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputInt("##PhysPort", &m_physConnPort, 0, 0);
    ImGui::EndGroup();

    ImGui::Spacing();
    ImGui::Text("%s", tr("conn.dbname_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##PhysDbName", tr("conn.dbname_hint"), m_physConnDbNameBuf, IM_ARRAYSIZE(m_physConnDbNameBuf));

    ImGui::Spacing();
    ImGui::Text("%s", tr("conn.user_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##PhysUser", m_physConnUserBuf, IM_ARRAYSIZE(m_physConnUserBuf));

    ImGui::Spacing();
    static constexpr std::array<const char *, 6> sslModes = {
        "disable", "allow", "prefer", "require", "verify-ca", "verify-full"};
    ImGui::Text("%s", tr("conn.ssl_label"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##PhysSslMode", sslModes[m_physConnSslModeIndex]))
    {
        for (int i = 0; i < static_cast<int>(sslModes.size()); ++i)
        {
            if (ImGui::Selectable(sslModes[i], m_physConnSslModeIndex == i))
                m_physConnSslModeIndex = i;
        }
        ImGui::EndCombo();
    }

    ImGui::Spacing();
    ImGui::Text("%s", tr("conn.password_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##PhysPass", m_physConnPassBuf, IM_ARRAYSIZE(m_physConnPassBuf), ImGuiInputTextFlags_Password);
    ImGui::Spacing();

    if (dizui::icons::button(ICON_LC_PLAY, tr("conn.btn_test"), "###TestConnection", ImVec2(0.0f, 0.0f)))
    {
        std::string connStr = "dbname=" + std::string(m_physConnDbNameBuf) +
                              " user=" + std::string(m_physConnUserBuf) +
                              " host=" + std::string(m_physConnHostBuf) +
                              " port=" + std::to_string(m_physConnPort) +
                              " sslmode=" + std::string(sslModes[m_physConnSslModeIndex]);
        if (std::strlen(m_physConnPassBuf) > 0)
            connStr += " password=" + std::string(m_physConnPassBuf);

        cppsqlx::Connection testConn(connStr);
        if (auto res = testConn.connect(); res.has_value())
        {
            m_physConnTestOk = true;
            m_physConnTestStatus = tr("conn.test_success");
            std::ignore = testConn.close();
        }
        else
        {
            m_physConnTestOk = false;
            m_physConnTestStatus = std::string(tr("conn.test_failure")) + " : " + res.error();
        }
    }

    if (!m_physConnTestStatus.empty())
    {
        ImGui::SameLine();
        ImVec4 statusCol = m_physConnTestOk ? ImVec4(0.3f, 0.85f, 0.45f, 1.0f) : ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
        ImGui::TextColored(statusCol, "%s", m_physConnTestStatus.c_str());
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);

    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_showPhysConnModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    bool canSavePhys = (std::strlen(m_physConnNameBuf) > 0) && (std::strlen(m_physConnDbNameBuf) > 0);
    if (!canSavePhys)
        ImGui::BeginDisabled();

    if (ImGui::Button(tr("btn.save"), ImVec2(120.0f, 0.0f)))
    {
        auto historyBefore = captureProjectHistorySnapshot();
        std::string newName(m_physConnNameBuf);
        cppsqlx::PhysicalConnection phys;
        phys.name_ = newName;
        phys.dbhost_ = std::string(m_physConnHostBuf);
        phys.dbport_ = m_physConnPort;
        phys.dbname_ = std::string(m_physConnDbNameBuf);
        phys.dbuser_ = std::string(m_physConnUserBuf);
        phys.dbpassword_ = std::string(m_physConnPassBuf);
        phys.sslmode_ = std::string(sslModes[m_physConnSslModeIndex]);

        if (m_isEditingPhysConn && !m_originalPhysConnName.empty() && m_originalPhysConnName != newName)
            m_activeProject->physicalConnections().erase(m_originalPhysConnName);

        m_activeProject->physicalConnections()[newName] = phys;
        m_activeProject->resolveDependencies();
        recordProjectHistoryAction(tr("history.save_connection"), std::move(historyBefore));

        m_showPhysConnModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!canSavePhys)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderLogicalConnectionModal()
{
    std::string logModalTitle = std::string(tr("conn.log_modal_title")) + "###LogConnModal";
    if (m_showLogConnModal)
        ImGui::OpenPopup(logModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(480.0f, 320.0f), ImGuiCond_Once);
    if (!ImGui::BeginPopupModal(logModalTitle.c_str(), &m_showLogConnModal, ImGuiWindowFlags_NoResize))
        return;

    dizui::icons::drawIconLabel(ICON_LC_GIT_BRANCH,
                                m_isEditingLogConn ? tr("conn.log_edit_subtitle") : tr("conn.log_new_subtitle"),
                                ImVec4(0.35f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("%s", tr("conn.log_name_label"));
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##LogName", tr("conn.log_name_hint"), m_logConnNameBuf, IM_ARRAYSIZE(m_logConnNameBuf));

    ImGui::Spacing();
    ImGui::TextColored(ImVec4(0.75f, 0.55f, 1.0f, 1.0f), "%s", tr("conn.env_mapping_header"));
    ImGui::Separator();
    ImGui::Spacing();

    auto renderEnvSelector = [&](const char *envLabel, const char *comboId, std::string &selectedPhys)
    {
        ImGui::Text("%-6s :", envLabel);
        ImGui::SameLine();
        ImGui::SetNextItemWidth(-1.0f);
        const char *preview = selectedPhys.empty() ? tr("conn.unassigned") : selectedPhys.c_str();
        if (ImGui::BeginCombo(comboId, preview))
        {
            if (ImGui::Selectable(tr("conn.unassigned"), selectedPhys.empty()))
                selectedPhys.clear();

            for (const auto &[physName, physObj] : m_activeProject->physicalConnections())
            {
                (void)physObj;
                if (ImGui::Selectable(physName.c_str(), selectedPhys == physName))
                    selectedPhys = physName;
            }
            ImGui::EndCombo();
        }
    };

    renderEnvSelector("DEV", "##LogDevCombo", m_logConnDevTarget);
    renderEnvSelector("TEST", "##LogTestCombo", m_logConnTestTarget);
    renderEnvSelector("PROD", "##LogProdCombo", m_logConnProdTarget);

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);

    if (ImGui::Button((std::string(tr("btn.cancel")) + "##LogModalCancel").c_str(), ImVec2(100.0f, 0.0f)))
    {
        m_showLogConnModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    bool canSaveLog = (std::strlen(m_logConnNameBuf) > 0);
    if (!canSaveLog)
        ImGui::BeginDisabled();

    if (ImGui::Button((std::string(tr("btn.save")) + "##LogModalSave").c_str(), ImVec2(120.0f, 0.0f)))
    {
        auto historyBefore = captureProjectHistorySnapshot();
        std::string newName(m_logConnNameBuf);
        auto &gateways = m_activeProject->logicalConnections();
        const auto &physMap = m_activeProject->physicalConnections();

        if (m_isEditingLogConn && !m_originalLogConnName.empty() && m_originalLogConnName != newName)
        {
            gateways.erase(m_originalLogConnName);
            if (m_selectedGateway == m_originalLogConnName)
                m_selectedGateway = newName;
        }

        cppsqlx::LogicalConnection gw(newName);
        if (!m_logConnDevTarget.empty() && physMap.contains(m_logConnDevTarget))
            gw.registerEnvironment("DEV", physMap.at(m_logConnDevTarget));
        if (!m_logConnTestTarget.empty() && physMap.contains(m_logConnTestTarget))
            gw.registerEnvironment("TEST", physMap.at(m_logConnTestTarget));
        if (!m_logConnProdTarget.empty() && physMap.contains(m_logConnProdTarget))
            gw.registerEnvironment("PROD", physMap.at(m_logConnProdTarget));

        gateways[newName] = std::move(gw);
        m_activeProject->resolveDependencies();
        recordProjectHistoryAction(tr("history.save_connection"), std::move(historyBefore));

        m_showLogConnModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!canSaveLog)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderConnectionModals()
{
    if (!m_activeProject)
        return;

    renderPhysicalConnectionModal();

    renderSimpleRenameModal(
        "conn.rename_phys_modal_title",
        "###RenamePhysConnModal",
        "conn.rename_phys_label",
        "##RenamePhysInput",
        m_showRenamePhysConnModal,
        m_renamePhysConnBuf,
        105.0f,
        [this](const std::string &newName)
        {
            auto &physMap = m_activeProject->physicalConnections();
            if (!m_renamingPhysConnOldName.empty() && m_renamingPhysConnOldName != newName && physMap.contains(m_renamingPhysConnOldName))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                cppsqlx::PhysicalConnection copy = physMap.at(m_renamingPhysConnOldName);
                copy.name_ = newName;
                physMap.erase(m_renamingPhysConnOldName);
                physMap[newName] = std::move(copy);
                m_activeProject->resolveDependencies();
                recordProjectHistoryAction(tr("history.rename_connection"), std::move(historyBefore));
            }
        });

    renderLogicalConnectionModal();

    renderSimpleRenameModal(
        "conn.rename_log_modal_title",
        "###RenameLogConnModal",
        "conn.rename_log_label",
        "##RenameLogInput",
        m_showRenameLogConnModal,
        m_renameLogConnBuf,
        105.0f,
        [this](const std::string &newName)
        {
            auto &gateways = m_activeProject->logicalConnections();
            if (!m_renamingLogConnOldName.empty() && m_renamingLogConnOldName != newName && gateways.contains(m_renamingLogConnOldName))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                cppsqlx::LogicalConnection copy = gateways.at(m_renamingLogConnOldName);
                copy.setName(newName);
                gateways.erase(m_renamingLogConnOldName);
                gateways[newName] = std::move(copy);
                m_activeProject->resolveDependencies();
                recordProjectHistoryAction(tr("history.rename_connection"), std::move(historyBefore));

                if (m_selectedGateway == m_renamingLogConnOldName)
                    m_selectedGateway = newName;
            }
        });
}
