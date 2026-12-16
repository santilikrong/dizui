#include "Application.hpp"
#include <Localization.hpp>
#include <SqlEditorHelpers.hpp>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace
{
    void drawLargeIconText(const char *icon, const char *label, float iconSize);

    ImFont *boldUiFont()
    {
        ImGuiIO &io = ImGui::GetIO();
        return io.Fonts->Fonts.Size > 2 ? io.Fonts->Fonts[2] : nullptr;
    }

    bool projectTreeNode(const char *label)
    {
        ImFont *font = boldUiFont();
        const ImGuiID id = ImGui::GetCurrentWindow()->GetID(label);
        const bool selected = ImGui::GetStateStorage()->GetInt(id, 0) != 0;
        if (font)
            ImGui::PushFont(font);
        if (selected)
            ImGui::PushStyleColor(ImGuiCol_Text, dizui::icons::Latte);
        const bool open = dizui::icons::treeNode(label);
        if (selected)
            ImGui::PopStyleColor();
        if (font)
            ImGui::PopFont();
        return open;
    }

    bool projectTreeNode(const char *glyph, const char *label, const char *id)
    {
        const std::string fullLabel = std::string("   ") + label + id;
        const ImGuiID itemId = ImGui::GetCurrentWindow()->GetID(fullLabel.c_str());
        const bool selected = ImGui::GetStateStorage()->GetInt(itemId, 0) != 0;
        ImFont *font = boldUiFont();
        if (font)
            ImGui::PushFont(font);
        if (selected)
            ImGui::PushStyleColor(ImGuiCol_Text, dizui::icons::Latte);
        const bool open = dizui::icons::treeNode(glyph, label, id);
        if (selected)
            ImGui::PopStyleColor();
        if (font)
            ImGui::PopFont();
        return open;
    }

    void drawProjectTreeTitle(const char *icon, const char *label, float iconSize)
    {
        ImFont *font = boldUiFont();
        if (font)
            ImGui::PushFont(font);
        drawLargeIconText(icon, label, iconSize);
        if (font)
            ImGui::PopFont();
    }

    void drawLargeIconText(const char *icon, const char *label, float iconSize)
    {
        ImGuiWindow *window = ImGui::GetCurrentWindow();
        if (window->SkipItems)
            return;

        ImGuiContext &g = *GImGui;
        ImFont *font = g.Font;
        ImVec2 padding(8.0f, 4.0f);
        float lineHeight = ImMax(iconSize, ImGui::GetTextLineHeight());
        ImVec2 size(iconSize + padding.x * 2.0f, lineHeight);
        ImVec2 posMax(window->DC.CursorPos.x + size.x, window->DC.CursorPos.y + size.y);
        ImRect bb(window->DC.CursorPos, posMax);

        ImGui::ItemSize(size, g.Style.FramePadding.y);
        if (!ImGui::ItemAdd(bb, 0))
            return;

        ImVec2 iconPos(bb.Min.x + padding.x, bb.Min.y + padding.y);
        iconPos.y += (lineHeight - iconSize) * 0.5f;
        window->DrawList->AddText(font, iconSize, iconPos, ImGui::GetColorU32(dizui::icons::Niagara), icon);

        ImGui::SameLine(0.0f, g.Style.ItemSpacing.x);
        float currentY = ImGui::GetCursorPosY();
        ImGui::SetCursorPosY(currentY + (lineHeight - ImGui::GetTextLineHeight()) * 0.5f);
        ImGui::Text("%s", label);
        ImGui::SetCursorPosY(currentY + lineHeight + g.Style.ItemSpacing.y);
        ImGui::Dummy(ImVec2(0.0f, 0.0f));
    }

    template <size_t N>
    void copyStringToBuffer(char (&dst)[N], const std::string &src)
    {
        std::snprintf(dst, N, "%s", src.c_str());
    }

    template <typename ExistsFn>
    std::string makeUniqueCopyName(const std::string &baseName, ExistsFn &&exists)
    {
        std::string candidate = baseName;
        int suffix = 2;
        while (exists(candidate))
        {
            candidate = baseName + "_" + std::to_string(suffix++);
        }
        return candidate;
    }

    template <size_t N, typename ConfirmFn>
    void renderFolderNameModal(
        const char *titleKey,
        const char *popupId,
        const char *inputId,
        bool &showModal,
        char (&buf)[N],
        ConfirmFn &&onConfirm)
    {
        std::string modalTitle = std::string(tr(titleKey)) + popupId;
        if (showModal)
            ImGui::OpenPopup(modalTitle.c_str());

        ImGui::SetNextWindowSize(ImVec2(380.0f, 145.0f), ImGuiCond_Once);
        if (!ImGui::BeginPopupModal(modalTitle.c_str(), &showModal, ImGuiWindowFlags_NoResize))
            return;

        ImGui::Text("%s", tr("explorer.folder_name_label"));
        ImGui::SetNextItemWidth(-1.0f);
        bool enterPressed = ImGui::InputText(inputId, buf, N, ImGuiInputTextFlags_EnterReturnsTrue);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
        {
            showModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();

        bool valid = (std::strlen(buf) > 0);
        if (!valid)
            ImGui::BeginDisabled();

        if (ImGui::Button(tr("btn.confirm"), ImVec2(110.0f, 0.0f)) || (enterPressed && valid))
        {
            onConfirm(std::string(buf));
            showModal = false;
            ImGui::CloseCurrentPopup();
        }

        if (!valid)
            ImGui::EndDisabled();

        ImGui::EndPopup();
    }
}

void Application::renderProjectExplorerTree()
{
    ImGuiWindowFlags panelFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse;
    ImGui::Begin("Panneau de Contrôle", nullptr, panelFlags);

    switch (m_currentTab)
    {
    case ActiveTab::Project:
        renderExplorerProjectSection();
        break;
    case ActiveTab::Search:
        drawLargeIconText(ICON_LC_SEARCH, tr("sidebar.search_title"), 14.0f);
        break;
    case ActiveTab::Git:
        drawLargeIconText(ICON_LC_GIT_BRANCH, tr("sidebar.git_title"), 14.0f);
        break;
    case ActiveTab::Package:
        drawLargeIconText(ICON_LC_BOX, tr("sidebar.package_title"), 14.0f);
        break;
    case ActiveTab::Settings:
        renderExplorerSettingsSection();
        break;
    }

    ImGui::End();
}

void Application::renderExplorerProjectSection()
{
    drawProjectTreeTitle(ICON_LC_BLOCKS, tr("explorer.project_space"), 14.0f);
    ImGui::Separator();
    ImGui::Spacing();

    if (!m_activeProject)
        return;

    ImGui::SetNextItemOpen(true, ImGuiCond_Once);
    if (!projectTreeNode(ICON_LC_LAYOUT_GRID, m_activeProject->name().c_str(), "###ProjectRootNode"))
        return;

    drawLargeIconText(ICON_LC_FOLDER_OPEN, (std::string(tr("explorer.path_label")) + " : " + m_activeProject->path()).c_str(), 14.0f);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    renderExplorerPhysicalConnections();
    renderExplorerLogicalConnections();
    renderExplorerDatasets();
    renderExplorerFlowOperators();
    renderExplorerSavedQueries();
    renderExplorerTasks();
    renderExplorerWorkflows();

    ImGui::TreePop();
}

void Application::renderExplorerPhysicalConnections()
{
    ImGui::PushID("PhysConnsRoot");
    std::string physRootLabel = std::string(tr("explorer.phys_conns_root")) + "###PhysConnsTree";
    bool physOpen = projectTreeNode(physRootLabel.c_str());

    if (ImGui::BeginPopupContextItem("PhysConnsRootContext", ImGuiPopupFlags_MouseButtonRight))
    {
        if (dizui::icons::selectable(ICON_LC_PLUS_CIRCLE, tr("explorer.ctx_create_phys"), "###CreatePhysConn"))
        {
            m_isEditingPhysConn = false;
            m_originalPhysConnName.clear();
            std::memset(m_physConnNameBuf, 0, sizeof(m_physConnNameBuf));
            copyStringToBuffer(m_physConnHostBuf, "localhost");
            m_physConnPort = 5432;
            std::memset(m_physConnDbNameBuf, 0, sizeof(m_physConnDbNameBuf));
            std::memset(m_physConnUserBuf, 0, sizeof(m_physConnUserBuf));
            std::memset(m_physConnPassBuf, 0, sizeof(m_physConnPassBuf));
            m_physConnTestStatus.clear();
            m_showPhysConnModal = true;
        }
        ImGui::EndPopup();
    }

    if (physOpen)
    {
        std::string physToDelete;
        for (const auto &[name, physConn] : m_activeProject->physicalConnections())
        {
            ImGui::PushID(name.c_str());
            std::string rowLabel = name + " (" + physConn.dbname_ + ")";
            dizui::icons::selectable(ICON_LC_SERVER, rowLabel.c_str(), "###PhysicalConnectionRow");

            if (ImGui::BeginPopupContextItem("PhysConnItemContext", ImGuiPopupFlags_MouseButtonRight))
            {
                if (ImGui::MenuItem(tr("explorer.ctx_edit_conn")))
                {
                    m_isEditingPhysConn = true;
                    m_originalPhysConnName = name;
                    copyStringToBuffer(m_physConnNameBuf, name);
                    copyStringToBuffer(m_physConnHostBuf, physConn.dbhost_);
                    m_physConnPort = physConn.dbport_;
                    copyStringToBuffer(m_physConnDbNameBuf, physConn.dbname_);
                    copyStringToBuffer(m_physConnUserBuf, physConn.dbuser_);
                    copyStringToBuffer(m_physConnPassBuf, physConn.dbpassword_);
                    m_physConnTestStatus.clear();
                    m_showPhysConnModal = true;

                    static constexpr std::array<const char *, 6> sslModes = {
                        "disable", "allow", "prefer", "require", "verify-ca", "verify-full"};
                    m_physConnSslModeIndex = 2; // "prefer" par défaut
                    for (int i = 0; i < static_cast<int>(sslModes.size()); ++i)
                    {
                        if (physConn.sslmode_ == sslModes[i])
                        {
                            m_physConnSslModeIndex = i;
                            break;
                        }
                    }
                }

                if (ImGui::MenuItem(tr("explorer.ctx_rename_conn")))
                {
                    m_renamingPhysConnOldName = name;
                    copyStringToBuffer(m_renamePhysConnBuf, name);
                    m_showRenamePhysConnModal = true;
                }

                ImGui::Separator();
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
                if (ImGui::MenuItem(tr("explorer.ctx_delete_conn")))
                    physToDelete = name;
                ImGui::PopStyleColor();
                ImGui::EndPopup();
            }
            ImGui::PopID();
        }

        if (!physToDelete.empty())
        {
            auto historyBefore = captureProjectHistorySnapshot();
            m_activeProject->physicalConnections().erase(physToDelete);
            recordProjectHistoryAction(tr("history.delete_connection"), std::move(historyBefore));
        }

        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Application::renderExplorerLogicalConnections()
{
    ImGui::PushID("LogConnsRoot");
    std::string logRootLabel = std::string(tr("explorer.log_conns_root")) + "###LogConnsTree";
    bool logOpen = projectTreeNode(logRootLabel.c_str());

    if (ImGui::BeginPopupContextItem("LogConnsRootContext", ImGuiPopupFlags_MouseButtonRight))
    {
        if (dizui::icons::menuItem(ICON_LC_PLUS_CIRCLE, tr("explorer.ctx_create_log"), "###CreateLogConnItem"))
        {
            m_isEditingLogConn = false;
            m_originalLogConnName.clear();
            std::memset(m_logConnNameBuf, 0, sizeof(m_logConnNameBuf));
            m_logConnDevTarget.clear();
            m_logConnTestTarget.clear();
            m_logConnProdTarget.clear();
            m_showLogConnModal = true;
        }
        ImGui::EndPopup();
    }

    if (logOpen)
    {
        std::string logToDelete;
        for (const auto &[name, logConn] : m_activeProject->logicalConnections())
        {
            ImGui::PushID(name.c_str());
            bool gwNodeOpen = projectTreeNode(name.c_str());

            if (ImGui::BeginPopupContextItem("LogConnItemContext", ImGuiPopupFlags_MouseButtonRight))
            {
                if (ImGui::MenuItem(tr("explorer.ctx_edit_conn")))
                {
                    m_isEditingLogConn = true;
                    m_originalLogConnName = name;
                    copyStringToBuffer(m_logConnNameBuf, name);
                    const auto &envs = logConn.environments();
                    m_logConnDevTarget = envs.contains("DEV") ? envs.at("DEV").name_ : "";
                    m_logConnTestTarget = envs.contains("TEST") ? envs.at("TEST").name_ : "";
                    m_logConnProdTarget = envs.contains("PROD") ? envs.at("PROD").name_ : "";
                    m_showLogConnModal = true;
                }

                if (ImGui::MenuItem(tr("explorer.ctx_rename_conn")))
                {
                    m_renamingLogConnOldName = name;
                    copyStringToBuffer(m_renameLogConnBuf, name);
                    m_showRenameLogConnModal = true;
                }

                ImGui::Separator();
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
                if (ImGui::MenuItem(tr("explorer.ctx_delete_conn")))
                    logToDelete = name;
                ImGui::PopStyleColor();
                ImGui::EndPopup();
            }

            if (gwNodeOpen)
            {
                for (const auto &[envName, physConn] : logConn.environments())
                {
                    if (projectTreeNode(envName.c_str()))
                    {
                        drawLargeIconText(ICON_LC_SERVER, (std::string(tr("explorer.cluster_label")) + " : " + physConn.name_).c_str(), 12.0f);
                        drawLargeIconText(ICON_LC_DATABASE, (std::string(tr("explorer.db_label")) + " : " + physConn.dbname_).c_str(), 12.0f);
                        ImGui::TreePop();
                    }
                }
                ImGui::TreePop();
            }
            ImGui::PopID();
        }

        if (!logToDelete.empty())
        {
            auto historyBefore = captureProjectHistorySnapshot();
            m_activeProject->logicalConnections().erase(logToDelete);
            if (m_selectedGateway == logToDelete)
            {
                m_selectedGateway.clear();
                m_selectedContext.clear();
            }
            recordProjectHistoryAction(tr("history.delete_connection"), std::move(historyBefore));
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Application::renderExplorerDatasets()
{
    ImGui::PushID("DatasetsHeaderNode");
    std::string datasetsRootLabel = std::string(tr("explorer.datasets_root")) + "###DatasetsTree";
    bool datasetsOpen = projectTreeNode(datasetsRootLabel.c_str());

    if (ImGui::BeginPopupContextItem("DatasetsContextMenu", ImGuiPopupFlags_MouseButtonRight))
    {
        if (dizui::icons::selectable(ICON_LC_REFRESH_CW, tr("explorer.ctx_reverse_datasets"), "###ReverseDatasets"))
        {
            m_showReverseModal = true;
            m_reverseSelectedObject.clear();
            m_cachedSchemas.clear();
        }
        ImGui::EndPopup();
    }

    if (datasetsOpen)
    {
        for (const auto &[name, dataset] : m_activeProject->datasets())
        {
            (void)dataset;
            ImGui::PushID(name.c_str());
            if (ImGui::Selectable(("##select_" + name).c_str(), false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, ImGui::GetTextLineHeightWithSpacing())))
            {
                m_reverseSelectedObject = name;
            }
            if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
            {
                ImGui::SetDragDropPayload("DND_DATASET_NODE", name.c_str(), name.size() + 1);
                drawLargeIconText(ICON_LC_TABLE, name.c_str(), 12.0f);
                ImGui::EndDragDropSource();
            }
            ImGui::SetCursorScreenPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y));
            drawLargeIconText(ICON_LC_TABLE, name.c_str(), 12.0f);
            ImGui::PopID();
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Application::renderExplorerFlowOperators()
{
    std::string flowOpsLabel = std::string(tr("explorer.flow_ops_root")) + "###FlowOpsTree";
    if (!projectTreeNode(flowOpsLabel.c_str()))
        return;

    ImGui::PushID("FilterDragRow");
    ImGui::Selectable("##select_filter_node", false, ImGuiSelectableFlags_AllowOverlap, ImVec2(0, ImGui::GetTextLineHeightWithSpacing()));
    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
    {
        const std::string payloadType = "WHERE_FILTER";
        ImGui::SetDragDropPayload("DND_PREDICATE_NODE", payloadType.c_str(), payloadType.size() + 1);
        drawLargeIconText(ICON_LC_FILTER, tr("explorer.where_filter_item"), 12.0f);
        ImGui::EndDragDropSource();
    }
    ImGui::SetCursorScreenPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMin().y));
    drawLargeIconText(ICON_LC_FILTER, tr("explorer.where_filter_item"), 12.0f);
    ImGui::PopID();
    ImGui::TreePop();
}

void Application::assignQueryToFolder(const std::string &queryName, const std::string &folderName)
{
    for (auto &sq : m_savedQueries)
    {
        if (sq.name == queryName)
        {
            sq.folder = folderName;
            if (m_activeProject)
                m_activeProject->setQueryFolder(sq.name, folderName);
            break;
        }
    }
}

void Application::renderExplorerQueryRow(int index, int &outDuplicateIdx)
{
    auto &saved = m_savedQueries[index];
    ImGui::PushID(index);

    if (ImGui::Selectable("##QueryRow", false, ImGuiSelectableFlags_AllowDoubleClick))
    {
        if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            loadQueryIntoVisualDesigner(saved);
    }

    if (ImGui::BeginPopupContextItem("QueryContextMenu"))
    {
        dizui::icons::drawDisabledIconLabel(ICON_LC_FILE_TEXT,
                                            (std::string(tr("explorer.query_prefix")) + " : " + saved.name).c_str());
        ImGui::Separator();

        if (dizui::icons::menuItem(ICON_LC_FOLDER_OPEN, tr("explorer.ctx_edit_designer")))
            loadQueryIntoVisualDesigner(saved);

        if (dizui::icons::menuItem(ICON_LC_SEARCH, tr("explorer.ctx_inspect_sql")))
        {
            m_inspectingQueryIndex = index;
            m_showInspectQueryModal = true;
        }

        // Sous-menu : Déplacer vers un dossier virtuel
        if (m_activeProject && dizui::icons::beginMenu(ICON_LC_FOLDER_INPUT, tr("explorer.ctx_move_to_folder")))
        {
            if (ImGui::MenuItem(tr("explorer.root_folder_option"), nullptr, saved.folder.empty()))
            {
                saved.folder.clear();
                m_activeProject->setQueryFolder(saved.name, "");
            }

            if (!m_activeProject->folders().empty())
                ImGui::Separator();

            for (const auto &folderName : m_activeProject->folders())
            {
                bool isCurrentFolder = (saved.folder == folderName);
                if (ImGui::MenuItem(folderName.c_str(), nullptr, isCurrentFolder))
                {
                    saved.folder = folderName;
                    m_activeProject->setQueryFolder(saved.name, folderName);
                }
            }
            ImGui::EndMenu();
        }

        ImGui::Separator();

        if (dizui::icons::menuItem(ICON_LC_TYPE, tr("explorer.ctx_rename")))
        {
            m_renamingQueryIndex = index;
            copyStringToBuffer(m_renameQueryBuf, saved.name);
            m_showRenameQueryModal = true;
        }

        if (dizui::icons::menuItem(ICON_LC_COPY, tr("explorer.ctx_duplicate")))
            outDuplicateIdx = index;

        ImGui::Separator();

        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
        if (dizui::icons::menuItem(ICON_LC_TRASH, tr("explorer.ctx_delete_project")))
        {
            m_deletingQueryIndex = index;
            m_showDeleteQueryModal = true;
        }
        ImGui::PopStyleColor();

        ImGui::EndPopup();
    }

    if (ImGui::IsItemHovered())
    {
        if (!saved.description.empty())
            ImGui::SetItemTooltip("%s\n%s", tr("explorer.query_hover_tooltip"), saved.description.c_str());
        else
            ImGui::SetItemTooltip("%s", tr("explorer.query_hover_tooltip"));
    }

    if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
    {
        ImGui::SetDragDropPayload("DND_CTE_QUERY_NODE", saved.name.c_str(), saved.name.size() + 1);
        drawLargeIconText(ICON_LC_FILE_TEXT, ("CTE : " + saved.name).c_str(), 12.0f);
        ImGui::EndDragDropSource();
    }

    ImGui::SameLine(0.0f, 0.0f);
    drawLargeIconText(ICON_LC_FILE_TEXT, saved.name.c_str(), 12.0f);
    ImGui::PopID();
}

void Application::renderExplorerSavedQueries()
{
    ImGui::PushID("SavedQueriesSection");
    std::string savedQueriesLabel = std::string(tr("explorer.saved_queries_root")) + "###SavedQueriesTree";
    bool queriesTreeOpen = projectTreeNode(savedQueriesLabel.c_str());

    // Cible Drag & Drop sur la racine : permet de sortir une requête d'un dossier
    if (m_activeProject && ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("DND_CTE_QUERY_NODE"))
        {
            assignQueryToFolder(static_cast<const char *>(payload->Data), "");
        }
        ImGui::EndDragDropTarget();
    }

    // Menu contextuel sur la racine : Créer un dossier logique
    if (ImGui::BeginPopupContextItem("SavedQueriesRootCtx", ImGuiPopupFlags_MouseButtonRight))
    {
        if (dizui::icons::menuItem(ICON_LC_FOLDER_PLUS, tr("explorer.ctx_new_folder")))
        {
            std::memset(m_newQueryFolderNameBuf, 0, sizeof(m_newQueryFolderNameBuf));
            m_showCreateQueryFolderModal = true;
        }
        ImGui::EndPopup();
    }

    if (queriesTreeOpen)
    {
        bool hasFolders = (m_activeProject && !m_activeProject->folders().empty());
        if (m_savedQueries.empty() && !hasFolders)
        {
            ImGui::TextDisabled("   %s", tr("explorer.no_queries"));
        }
        else
        {
            int queryIndexToDuplicate = -1;
            int totalQueries = static_cast<int>(m_savedQueries.size());

            // A. Affichage des dossiers logiques (Finance, RH, etc.)
            std::string folderToDelete;
            for (const auto &folderName : m_activeProject->folders())
            {
                ImGui::PushID(("QueryFolder_" + folderName).c_str());
                bool folderOpen = projectTreeNode(ICON_LC_FOLDER, folderName.c_str(), "###QueryFolderNode");

                // Cible Drag & Drop : déposer une requête dans ce dossier
                if (ImGui::BeginDragDropTarget())
                {
                    if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("DND_CTE_QUERY_NODE"))
                    {
                        assignQueryToFolder(static_cast<const char *>(payload->Data), folderName);
                    }
                    ImGui::EndDragDropTarget();
                }

                // Menu contextuel du dossier : Renommer / Supprimer
                if (ImGui::BeginPopupContextItem("QueryFolderContextMenu"))
                {
                    if (dizui::icons::menuItem(ICON_LC_TYPE, tr("explorer.ctx_rename_folder")))
                    {
                        m_renamingQueryFolderOldName = folderName;
                        copyStringToBuffer(m_renameQueryFolderBuf, folderName);
                        m_showRenameQueryFolderModal = true;
                    }

                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
                    if (dizui::icons::menuItem(ICON_LC_TRASH, tr("explorer.ctx_delete_folder")))
                        folderToDelete = folderName;
                    ImGui::PopStyleColor();
                    ImGui::EndPopup();
                }

                if (folderOpen)
                {
                    for (int i = 0; i < totalQueries; ++i)
                    {
                        if (m_savedQueries[i].folder == folderName)
                            renderExplorerQueryRow(i, queryIndexToDuplicate);
                    }
                    ImGui::TreePop();
                }
                ImGui::PopID();
            }

            if (!folderToDelete.empty())
            {
                auto historyBefore = captureProjectHistorySnapshot();
                m_activeProject->removeFolder(folderToDelete, true);
                for (auto &sq : m_savedQueries)
                {
                    if (sq.folder == folderToDelete)
                        sq.folder.clear();
                }
                recordProjectHistoryAction(tr("history.delete_query_folder"), std::move(historyBefore));
            }

            // B. Affichage des requêtes sans dossier (à la racine)
            for (int i = 0; i < totalQueries; ++i)
            {
                if (m_savedQueries[i].folder.empty())
                    renderExplorerQueryRow(i, queryIndexToDuplicate);
            }

            // Duplication différée hors de la boucle d'itération
            if (queryIndexToDuplicate >= 0 && queryIndexToDuplicate < static_cast<int>(m_savedQueries.size()))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                SavedQuery copy = m_savedQueries[queryIndexToDuplicate];
                std::string baseName = copy.name + tr("explorer.copy_suffix");
                copy.name = makeUniqueCopyName(baseName, [this](const std::string &candidate)
                                               { return std::any_of(m_savedQueries.begin(), m_savedQueries.end(),
                                                                    [&candidate](const SavedQuery &q)
                                                                    { return q.name == candidate; }); });
                if (!copy.folder.empty())
                    m_activeProject->setQueryFolder(copy.name, copy.folder);
                m_savedQueries.push_back(std::move(copy));
                recordProjectHistoryAction(tr("history.duplicate_query"), std::move(historyBefore));
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Application::openTaskEditor(const cppsqlx::Task &task)
{
    m_targetTaskName = task.name();
    m_editTaskUnits.clear();
    for (const auto &[stepId, unit] : task.steps())
    {
        (void)stepId;
        m_editTaskUnits.push_back(unit);
    }
    m_showEditTaskModal = true;
}

void Application::renderExplorerTasks()
{
    ImGui::PushID("TasksHeaderNode");
    std::string tasksRootLabel = std::string(tr("explorer.tasks_root")) + "###TasksTree";
    bool tasksOpen = projectTreeNode(tasksRootLabel.c_str());

    if (ImGui::BeginPopupContextItem("TasksContextMenu", ImGuiPopupFlags_MouseButtonRight))
    {
        if (dizui::icons::selectable(ICON_LC_PLUS_CIRCLE, tr("explorer.ctx_new_task"), "###CreateTask"))
        {
            m_showCreateTaskModal = true;
            m_selectedQueryIndexForTask = -1;
            m_selectedTargetTypeIndex = 0;
            std::memset(m_newTaskNameBuf, 0, sizeof(m_newTaskNameBuf));
            std::memset(m_newTaskStepNameBuf, 0, sizeof(m_newTaskStepNameBuf));
        }
        ImGui::EndPopup();
    }

    if (tasksOpen)
    {
        if (m_savedTasks.empty())
        {
            ImGui::TextDisabled("   %s", tr("explorer.no_tasks"));
        }
        else
        {
            std::string taskToDuplicate;

            for (const auto &task : m_savedTasks)
            {
                ImGui::PushID(task.name().c_str());
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12.0f);
                std::string rowLabel = task.name();
                if (dizui::icons::selectable(ICON_LC_ACTIVITY, rowLabel.c_str(), "###TaskRow", false, ImGuiSelectableFlags_AllowDoubleClick, ImVec2(0.0f, 22.0f)))
                {
                    if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                        openTaskEditor(task);
                }

                // 1. Menu contextuel clic droit sur la Tâche
                if (ImGui::BeginPopupContextItem(("TaskItemCtx_" + task.name()).c_str(), ImGuiPopupFlags_MouseButtonRight))
                {
                    dizui::icons::drawDisabledIconLabel(ICON_LC_ACTIVITY,
                                                        (std::string(tr("explorer.pipeline_prefix")) + " : " + task.name()).c_str());
                    ImGui::Separator();

                    if (dizui::icons::menuItem(ICON_LC_EDIT, tr("explorer.ctx_edit_steps")))
                        openTaskEditor(task);

                    if (dizui::icons::menuItem(ICON_LC_TYPE, tr("explorer.ctx_rename")))
                    {
                        m_targetTaskName = task.name();
                        copyStringToBuffer(m_editTaskNameBuf, task.name());
                        m_showRenameTaskModal = true;
                    }

                    if (dizui::icons::menuItem(ICON_LC_COPY, tr("explorer.ctx_duplicate")))
                        taskToDuplicate = task.name();

                    ImGui::Separator();

                    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
                    if (dizui::icons::menuItem(ICON_LC_TRASH, tr("explorer.ctx_delete")))
                    {
                        m_targetTaskName = task.name();
                        m_showDeleteTaskModal = true;
                    }
                    ImGui::PopStyleColor();

                    ImGui::EndPopup();
                }

                // 2. Source Drag & Drop vers le Workflow Designer
                if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID))
                {
                    ImGui::SetDragDropPayload("DND_WORKFLOW_TASK_NODE", task.name().c_str(), task.name().length() + 1);
                    dizui::icons::drawIconLabel(ICON_LC_ACTIVITY,
                                                (std::string(tr("explorer.schedule_prefix")) + " : " + task.name()).c_str(),
                                                ImVec4(0.4f, 0.75f, 1.0f, 1.0f));
                    ImGui::EndDragDropSource();
                }

                // 3. Info-bulle des étapes
                if (ImGui::IsItemHovered())
                {
                    std::string tooltipTxt = std::string(tr("explorer.pipeline_prefix")) + " : " + task.name() + "\n" + tr("explorer.seq_steps_label");
                    if (task.steps().empty())
                    {
                        tooltipTxt += std::string("\n   ") + tr("explorer.no_steps_item");
                    }
                    else
                    {
                        for (const auto &[stepId, unit] : task.steps())
                        {
                            std::string stepDesc = unit.name;
                            if (std::holds_alternative<cppsqlx::DropTableQuery>(unit.query))
                                stepDesc = "DROP TABLE IF EXISTS " + unit.name;
                            else if (std::holds_alternative<cppsqlx::TruncateTableQuery>(unit.query))
                                stepDesc = "TRUNCATE TABLE " + unit.name;
                            tooltipTxt += "\n   [" + std::string(tr("task.step_prefix")) + " " + std::to_string(stepId) + "] -> " + stepDesc;
                        }
                    }
                    ImGui::SetItemTooltip("%s", tooltipTxt.c_str());
                }
                ImGui::PopID();
            }

            // Traitement différé de la duplication hors de la boucle
            if (!taskToDuplicate.empty())
            {
                auto it = std::find_if(m_savedTasks.begin(), m_savedTasks.end(),
                                       [&taskToDuplicate](const cppsqlx::Task &t)
                                       { return t.name() == taskToDuplicate; });
                if (it != m_savedTasks.end())
                {
                    auto historyBefore = captureProjectHistorySnapshot();
                    std::string baseCopyName = taskToDuplicate + tr("explorer.copy_suffix");
                    std::string copyName = makeUniqueCopyName(baseCopyName, [this](const std::string &candidate)
                                                              { return std::any_of(m_savedTasks.begin(), m_savedTasks.end(),
                                                                                   [&candidate](const cppsqlx::Task &t)
                                                                                   { return t.name() == candidate; }); });
                    cppsqlx::Task clonedTask(copyName);
                    for (const auto &[stepId, unit] : it->steps())
                        clonedTask.addStep(stepId, unit);
                    m_savedTasks.push_back(std::move(clonedTask));
                    recordProjectHistoryAction(tr("history.duplicate_task"), std::move(historyBefore));
                }
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Application::renderExplorerWorkflows()
{
    std::string savedWfLabel = std::string(tr("explorer.saved_workflows_root")) + "###SavedWorkflowsTreeNode";
    if (!projectTreeNode(savedWfLabel.c_str()))
        return;

    if (m_savedWorkflows.empty())
    {
        ImGui::TextDisabled("   %s", tr("explorer.no_workflows"));
    }
    else
    {
        int workflowIndexToDelete = -1;
        int totalWorkflows = static_cast<int>(m_savedWorkflows.size());
        for (int i = 0; i < totalWorkflows; ++i)
        {
            auto &wf = m_savedWorkflows[i];
            ImGui::PushID(i);

            if (ImGui::Selectable("##WorkflowRow", false, ImGuiSelectableFlags_AllowDoubleClick))
            {
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                    loadWorkflowIntoVisualDesigner(wf);
            }

            if (ImGui::BeginPopupContextItem("WorkflowContextMenu"))
            {
                if (ImGui::MenuItem(tr("explorer.ctx_edit_designer")))
                    loadWorkflowIntoVisualDesigner(wf);

                if (ImGui::MenuItem(tr("explorer.ctx_rename_simple")))
                {
                    m_renamingWorkflowIndex = i;
                    copyStringToBuffer(m_renameWorkflowBuf, wf.name);
                    m_showRenameWorkflowModal = true;
                }

                ImGui::Separator();
                ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
                if (ImGui::MenuItem(tr("explorer.ctx_delete_project_simple")))
                    workflowIndexToDelete = i;
                ImGui::PopStyleColor();
                ImGui::EndPopup();
            }

            if (ImGui::IsItemHovered())
            {
                if (!wf.description.empty())
                    ImGui::SetItemTooltip("%s\n%s", tr("explorer.query_hover_tooltip"), wf.description.c_str());
                else
                    ImGui::SetItemTooltip("%s", tr("explorer.query_hover_tooltip"));
            }

            ImGui::SameLine(0.0f, 0.0f);
            drawLargeIconText(ICON_LC_ACTIVITY, wf.name.c_str(), 12.0f);
            ImGui::PopID();
        }

        if (workflowIndexToDelete >= 0)
        {
            auto historyBefore = captureProjectHistorySnapshot();
            m_savedWorkflows.erase(m_savedWorkflows.begin() + workflowIndexToDelete);
            recordProjectHistoryAction(tr("history.delete_workflow"), std::move(historyBefore));
        }
    }
    ImGui::TreePop();
}

void Application::renderExplorerSettingsSection()
{
    drawLargeIconText(ICON_LC_SETTINGS, tr("sidebar.settings_title"), 14.0f);
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.0f, 1.0f), "%s", tr("settings.appearance_header"));
    ImGui::Spacing();

    const char *themeNames[] = {
        tr("settings.theme_dark_full"),
        tr("settings.theme_light_full"),
        tr("settings.theme_nord_full"),
        tr("settings.theme_dracula_full"),
        tr("settings.theme_gruvbox_full"),
        tr("settings.theme_solarized_full"),
        tr("settings.theme_high_contrast_full"),
        tr("settings.theme_tokyo_night_full"),
        tr("settings.theme_catppuccin_full"),
        tr("settings.theme_monokai_full")};

    int currentThemeIdx = static_cast<int>(m_currentTheme);
    ImGui::Text("%s", tr("settings.palette_label"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::Combo("##AppThemeSelector", &currentThemeIdx, themeNames, IM_ARRAYSIZE(themeNames)))
        applyTheme(static_cast<AppTheme>(currentThemeIdx));

    ImGui::Spacing();
    ImGui::Text("%s", tr("settings.font_label"));
    ImGui::SetNextItemWidth(-1.0f);
    const auto &systemFonts = m_renderEngine->systemFonts();
    const std::string &selectedFontPath = m_renderEngine->selectedFontPath();
    std::string selectedFontName = tr("settings.font_default");
    for (const auto &font : systemFonts)
    {
        if (font.path == selectedFontPath)
        {
            selectedFontName = font.name;
            break;
        }
    }
    if (ImGui::BeginCombo("##AppFontSelector", selectedFontName.c_str()))
    {
        if (ImGui::Selectable(tr("settings.font_default"), selectedFontPath.empty()))
            m_renderEngine->requestFontChange("");
        for (size_t i = 0; i < systemFonts.size(); ++i)
        {
            const auto &font = systemFonts[i];
            const std::string displayName = font.name + " (" + std::filesystem::path(font.path).parent_path().filename().string() + ")";
            const std::string itemId = displayName + "###SystemFont" + std::to_string(i);
            if (ImGui::Selectable(itemId.c_str(), font.path == selectedFontPath))
                m_renderEngine->requestFontChange(font.path);
            ImGui::SetItemTooltip("%s", font.path.c_str());
        }
        ImGui::EndCombo();
    }

    float transparencyPercent = m_backgroundTransparency * 100.0f;
    ImGui::Text("%s", tr("settings.background_transparency"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##BackgroundTransparency", &transparencyPercent, 0.0f, 65.0f, "%.0f%%"))
    {
        m_backgroundTransparency = transparencyPercent / 100.0f;
        applyTheme(m_currentTheme);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    struct ThemePreset
    {
        const char *labelKey;
        AppTheme theme;
        ImVec4 swatch;
    };

    static constexpr std::array<ThemePreset, 10> presets = {{
        {"settings.theme_dark_short", AppTheme::DarkModern, ImVec4(0.10f, 0.11f, 0.13f, 1.0f)},
        {"settings.theme_light_short", AppTheme::Light, ImVec4(0.95f, 0.96f, 0.98f, 1.0f)},
        {"settings.theme_nord_short", AppTheme::Nord, ImVec4(0.18f, 0.20f, 0.25f, 1.0f)},
        {"settings.theme_dracula_short", AppTheme::Dracula, ImVec4(0.16f, 0.16f, 0.21f, 1.0f)},
        {"settings.theme_gruvbox_short", AppTheme::Gruvbox, ImVec4(0.24f, 0.22f, 0.20f, 1.0f)},
        {"settings.theme_solarized_short", AppTheme::SolarizedLight, ImVec4(0.99f, 0.96f, 0.89f, 1.0f)},
        {"settings.theme_high_contrast_short", AppTheme::HighContrast, ImVec4(0.0f, 0.0f, 0.0f, 1.0f)},
        {"settings.theme_tokyo_night_short", AppTheme::TokyoNight, ImVec4(0.10f, 0.11f, 0.15f, 1.0f)},
        {"settings.theme_catppuccin_short", AppTheme::CatppuccinMocha, ImVec4(0.12f, 0.12f, 0.18f, 1.0f)},
        {"settings.theme_monokai_short", AppTheme::Monokai, ImVec4(0.15f, 0.15f, 0.13f, 1.0f)},
    }};

    for (const auto &preset : presets)
    {
        bool isSelected = (m_currentTheme == preset.theme);
        int themeId = static_cast<int>(preset.theme);
        ImGui::ColorButton(("##swatch_" + std::to_string(themeId)).c_str(), preset.swatch,
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker, ImVec2(18.0f, 18.0f));
        ImGui::SameLine();
        std::string itemLabel = std::string(tr(preset.labelKey)) + "###ThemePreset_" + std::to_string(themeId);
        if (ImGui::Selectable(itemLabel.c_str(), isSelected))
            applyTheme(preset.theme);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.0f, 1.0f), "%s", tr("settings.query_designer_header"));
    ImGui::Spacing();

    ImGui::Text("%s", tr("settings.designer_result_limit"));
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputInt("##DesignerResultLimit", &m_designerResultLimit, 50, 500))
    {
        if (m_designerResultLimit < 0)
            m_designerResultLimit = 0;
    }
    if (ImGui::IsItemHovered())
        ImGui::SetItemTooltip("%s", tr("settings.designer_result_limit_tooltip"));
}

void Application::renderTaskManagementModals()
{
    renderEditTaskStepsModal();
    renderRenameTaskModal();
    renderDeleteTaskModal();
}

void Application::renderEditTaskStepsModal()
{
    std::string editTaskTitle = std::string(tr("edit_task.modal_title")) + "###EditTaskStepsModal";
    if (m_showEditTaskModal)
        ImGui::OpenPopup(editTaskTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(740.0f, 470.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(editTaskTitle.c_str(), &m_showEditTaskModal, ImGuiWindowFlags_NoResize))
        return;

    dizui::icons::drawIconLabel(ICON_LC_ACTIVITY,
                                (std::string(tr("explorer.pipeline_prefix")) + " : " + m_targetTaskName).c_str(),
                                ImVec4(0.35f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    // Zone d'ajout d'une nouvelle étape depuis les requêtes enregistrées
    ImGui::Text("%s", tr("edit_task.add_step_label"));
    static int s_editTaskQueryIdx = 0;
    static std::array<char, 256> s_editTaskNewStepName{};

    if (m_savedQueries.empty())
    {
        ImGui::TextDisabled("  %s", tr("edit_task.no_saved_queries"));
    }
    else
    {
        if (s_editTaskQueryIdx >= static_cast<int>(m_savedQueries.size()))
            s_editTaskQueryIdx = 0;

        ImGui::SetNextItemWidth(220.0f);
        if (ImGui::BeginCombo("##EditTaskQueryCombo", m_savedQueries[s_editTaskQueryIdx].name.c_str()))
        {
            for (int qIdx = 0; qIdx < static_cast<int>(m_savedQueries.size()); ++qIdx)
            {
                if (ImGui::Selectable(m_savedQueries[qIdx].name.c_str(), s_editTaskQueryIdx == qIdx))
                {
                    s_editTaskQueryIdx = qIdx;
                    if (std::strlen(s_editTaskNewStepName.data()) == 0)
                        std::snprintf(s_editTaskNewStepName.data(), s_editTaskNewStepName.size(), "%s", m_savedQueries[qIdx].name.c_str());
                }
            }
            ImGui::EndCombo();
        }

        ImGui::SameLine();
        ImGui::SetNextItemWidth(190.0f);
        ImGui::InputTextWithHint("##EditTaskStepLabel", tr("edit_task.step_name_hint"), s_editTaskNewStepName.data(), s_editTaskNewStepName.size());

        ImGui::SameLine();
        if (dizui::icons::button(ICON_LC_PLUS, tr("edit_task.btn_add_step"), "###EditTaskAddStepBtn", ImVec2(165.0f, 0.0f)))
        {
            cppsqlx::UnitSelect newUnit{};
            newUnit.name = (std::strlen(s_editTaskNewStepName.data()) > 0)
                               ? std::string(s_editTaskNewStepName.data())
                               : m_savedQueries[s_editTaskQueryIdx].name;
            newUnit.query = cppsqlx::SelectQuery::fromJSON(m_savedQueries[s_editTaskQueryIdx].compiledSelectJson).value_or(cppsqlx::SelectQuery());
            newUnit.parameterVariables = m_savedQueries[s_editTaskQueryIdx].parameterNames;

            m_editTaskUnits.push_back(std::move(newUnit));
            s_editTaskNewStepName.fill('\0');
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Liste ordonnée des étapes existantes
    ImGui::Text("%s (%d %s) :", tr("edit_task.sequence_label"), static_cast<int>(m_editTaskUnits.size()), tr("edit_task.steps_unit"));
    ImGui::BeginChild("EditTaskStepsZone", ImVec2(-1.0f, 230.0f), true);

    int moveUp = -1;
    int moveDown = -1;
    int removeIdx = -1;

    // Action de maintenance demandée sur l'étape à l'index `targetIdx` :
    // 0 = Rien, 1 = Truncate, 2 = Drop
    int maintChangeTargetIdx = -1;
    int maintChangeMode = -1;

    for (int i = 0; i < static_cast<int>(m_editTaskUnits.size()); ++i)
    {
        ImGui::PushID(i);
        auto &unit = m_editTaskUnits[i];
        const bool isDropStep = std::holds_alternative<cppsqlx::DropTableQuery>(unit.query);
        const bool isTruncateStep = std::holds_alternative<cppsqlx::TruncateTableQuery>(unit.query);
        const bool isMaintenanceStep = (isDropStep || isTruncateStep);
        const bool isTableTarget = (unit.targetType == cppsqlx::TargetType::Table && !isMaintenanceStep);

        if (isDropStep)
        {
            ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.25f, 1.0f), "[%s %d]  DROP TABLE IF EXISTS %s",
                               tr("task.step_prefix"), i + 1, unit.name.c_str());
        }
        else if (isTruncateStep)
        {
            ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.30f, 1.0f), "[%s %d]  TRUNCATE TABLE %s",
                               tr("task.step_prefix"), i + 1, unit.name.c_str());
        }
        else
        {
            ImGui::Text("[%s %d]  %s", tr("task.step_prefix"), i + 1, unit.name.c_str());
        }

        // Contrôles de cible et de maintenance avant exécution (uniquement sur les étapes non-maintenance)
        if (!isMaintenanceStep)
        {
            const char *targetTypeLabels[] = {"SubQuery", "Temp Table", "View", "Table"};
            int currentTargetIdx = static_cast<int>(unit.targetType);

            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 385.0f);
            ImGui::SetNextItemWidth(105.0f);
            if (ImGui::Combo("##StepTargetType", &currentTargetIdx, targetTypeLabels, IM_ARRAYSIZE(targetTypeLabels)))
            {
                unit.targetType = static_cast<cppsqlx::TargetType>(currentTargetIdx);
                if (unit.targetType == cppsqlx::TargetType::Table)
                {
                    if (std::holds_alternative<cppsqlx::SelectQuery>(unit.query))
                    {
                        auto selectCopy = std::get<cppsqlx::SelectQuery>(unit.query);
                        unit.convertToInsert(selectCopy);
                    }
                }
                else
                {
                    // Retire d'éventuelles étapes Drop/Truncate si la cible n'est plus une Table
                    maintChangeTargetIdx = i;
                    maintChangeMode = 0;
                }
            }

            if (unit.targetType == cppsqlx::TargetType::Table)
            {
                // Détecte l'état actuel (0 = Rien, 1 = Truncate, 2 = Drop) en regardant l'étape précédente
                int currentMaintMode = 0;
                if (i > 0 && m_editTaskUnits[i - 1].name == unit.name)
                {
                    if (std::holds_alternative<cppsqlx::TruncateTableQuery>(m_editTaskUnits[i - 1].query))
                        currentMaintMode = 1;
                    else if (std::holds_alternative<cppsqlx::DropTableQuery>(m_editTaskUnits[i - 1].query))
                        currentMaintMode = 2;
                }

                const char *maintLabels[] = {"Rien", "Truncate avant", "Drop avant"};
                ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 270.0f);
                ImGui::SetNextItemWidth(160.0f);
                if (ImGui::Combo("##PreStepAction", &currentMaintMode, maintLabels, IM_ARRAYSIZE(maintLabels)))
                {
                    maintChangeTargetIdx = i;
                    maintChangeMode = currentMaintMode;
                }
            }
        }

        ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 95.0f);
        if (dizui::icons::smallButton(ICON_LC_ARROW_UP, "###MoveStepUp") && i > 0)
            moveUp = i;
        ImGui::SameLine();
        if (dizui::icons::smallButton(ICON_LC_ARROW_DOWN, "###MoveStepDown") && i + 1 < static_cast<int>(m_editTaskUnits.size()))
            moveDown = i;
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
        if (dizui::icons::smallButton(ICON_LC_TRASH, "###RemoveTaskStep"))
            removeIdx = i;
        ImGui::PopStyleColor();

        ImGui::PopID();
    }

    auto makeMaintenanceUnit = [](const cppsqlx::UnitSelect &source)
    {
        cppsqlx::UnitSelect maintUnit{};
        maintUnit.name = source.name;
        maintUnit.quoted = source.quoted;
        maintUnit.parameterVariables = source.parameterVariables;
        return maintUnit;
    };

    // Application de l'action choisie dans le menu déroulant (Rien / Truncate / Drop)
    if (maintChangeTargetIdx >= 0 && maintChangeMode >= 0)
    {
        const std::string targetTableName = m_editTaskUnits[maintChangeTargetIdx].name;

        // 1. Retire d'abord toute étape Drop ou Truncate contiguë placée juste avant
        int insertPos = maintChangeTargetIdx;
        while (insertPos > 0 &&
               m_editTaskUnits[insertPos - 1].name == targetTableName &&
               (std::holds_alternative<cppsqlx::DropTableQuery>(m_editTaskUnits[insertPos - 1].query) ||
                std::holds_alternative<cppsqlx::TruncateTableQuery>(m_editTaskUnits[insertPos - 1].query)))
        {
            m_editTaskUnits.erase(m_editTaskUnits.begin() + (insertPos - 1));
            --insertPos;
        }

        // 2. Insère la nouvelle étape si Truncate (1) ou Drop (2) est sélectionné
        if (maintChangeMode == 1)
        {
            cppsqlx::UnitSelect truncateUnit = makeMaintenanceUnit(m_editTaskUnits[insertPos]);
            truncateUnit.convertToTruncateTable(false, false);
            m_editTaskUnits.insert(m_editTaskUnits.begin() + insertPos, std::move(truncateUnit));
        }
        else if (maintChangeMode == 2)
        {
            cppsqlx::UnitSelect dropUnit = makeMaintenanceUnit(m_editTaskUnits[insertPos]);
            dropUnit.convertToDropTable(true);
            m_editTaskUnits.insert(m_editTaskUnits.begin() + insertPos, std::move(dropUnit));
        }
    }

    if (moveUp > 0)
        std::swap(m_editTaskUnits[moveUp], m_editTaskUnits[moveUp - 1]);
    if (moveDown >= 0 && moveDown + 1 < static_cast<int>(m_editTaskUnits.size()))
        std::swap(m_editTaskUnits[moveDown], m_editTaskUnits[moveDown + 1]);
    if (removeIdx >= 0)
        m_editTaskUnits.erase(m_editTaskUnits.begin() + removeIdx);

    ImGui::EndChild();
    ImGui::Spacing();

    if (ImGui::Button(tr("btn.save"), ImVec2(120.0f, 0.0f)))
    {
        auto it = std::find_if(m_savedTasks.begin(), m_savedTasks.end(),
                               [this](const cppsqlx::Task &t)
                               { return t.name() == m_targetTaskName; });
        if (it != m_savedTasks.end())
        {
            auto historyBefore = captureProjectHistorySnapshot();
            cppsqlx::Task updatedTask(m_targetTaskName);
            for (size_t idx = 0; idx < m_editTaskUnits.size(); ++idx)
                updatedTask.addStep(static_cast<int>(idx + 1), m_editTaskUnits[idx]);
            *it = std::move(updatedTask);
            recordProjectHistoryAction(tr("history.edit_task"), std::move(historyBefore));
        }
        m_showEditTaskModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("btn.cancel"), ImVec2(110.0f, 0.0f)))
    {
        m_showEditTaskModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Application::renderRenameTaskModal()
{
    std::string renTaskTitle = std::string(tr("rename_task.modal_title")) + "###RenameTaskModal";
    if (m_showRenameTaskModal)
        ImGui::OpenPopup(renTaskTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(400.0f, 150.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(renTaskTitle.c_str(), &m_showRenameTaskModal, ImGuiWindowFlags_NoResize))
        return;

    ImGui::Text("%s '%s' :", tr("rename_task.new_name_for"), m_targetTaskName.c_str());
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##RenameTaskBuf", m_editTaskNameBuf, sizeof(m_editTaskNameBuf));
    ImGui::Spacing();

    std::string newName(m_editTaskNameBuf);
    bool canRename = !newName.empty() &&
                     (newName == m_targetTaskName ||
                      std::none_of(m_savedTasks.begin(), m_savedTasks.end(),
                                   [&newName](const cppsqlx::Task &t)
                                   { return t.name() == newName; }));

    if (!canRename)
        ImGui::BeginDisabled();

    if (ImGui::Button(tr("btn.confirm"), ImVec2(110.0f, 0.0f)))
    {
        if (newName != m_targetTaskName)
        {
            auto historyBefore = captureProjectHistorySnapshot();
            auto it = std::find_if(m_savedTasks.begin(), m_savedTasks.end(),
                                   [this](const cppsqlx::Task &t)
                                   { return t.name() == m_targetTaskName; });
            if (it != m_savedTasks.end())
            {
                cppsqlx::Task renamedTask(newName);
                for (const auto &[stepId, unit] : it->steps())
                    renamedTask.addStep(stepId, unit);
                *it = std::move(renamedTask);

                // Mise à jour automatique des nœuds du Workflow Designer qui référencent cette tâche
                for (auto &wfNode : m_workflowNodes)
                {
                    if (wfNode.taskName == m_targetTaskName)
                        wfNode.taskName = newName;
                }
                recordProjectHistoryAction(tr("history.rename_task"), std::move(historyBefore));
            }
        }
        m_showRenameTaskModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!canRename)
        ImGui::EndDisabled();

    ImGui::SameLine();
    if (ImGui::Button(tr("btn.cancel"), ImVec2(110.0f, 0.0f)))
    {
        m_showRenameTaskModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Application::renderDeleteTaskModal()
{
    std::string delTaskTitle = std::string(tr("delete_task.modal_title")) + "###DeleteTaskModal";
    if (m_showDeleteTaskModal)
        ImGui::OpenPopup(delTaskTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(420.0f, 155.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(delTaskTitle.c_str(), &m_showDeleteTaskModal, ImGuiWindowFlags_NoResize))
        return;

    ImGui::TextWrapped("%s '%s' %s", tr("delete_task.confirm_prefix"), m_targetTaskName.c_str(), tr("delete_task.confirm_suffix"));
    ImGui::Spacing();

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.22f, 0.22f, 1.0f));
    if (ImGui::Button(tr("explorer.ctx_delete"), ImVec2(120.0f, 0.0f)))
    {
        auto historyBefore = captureProjectHistorySnapshot();
        std::erase_if(m_savedTasks, [this](const cppsqlx::Task &t)
                      { return t.name() == m_targetTaskName; });
        recordProjectHistoryAction(tr("history.delete_task"), std::move(historyBefore));
        m_targetTaskName.clear();
        m_showDeleteTaskModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::PopStyleColor();

    ImGui::SameLine();
    if (ImGui::Button(tr("btn.cancel"), ImVec2(110.0f, 0.0f)))
    {
        m_targetTaskName.clear();
        m_showDeleteTaskModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Application::renderQueryInspectAndDeleteModals()
{
    renderInspectQueryModal();
    renderDeleteQueryModal();
}

void Application::renderInspectQueryModal()
{
    std::string inspectModalTitle = std::string(tr("inspect_query.modal_title")) + "###InspectQueryModal";
    if (m_showInspectQueryModal && m_inspectingQueryIndex >= 0 && m_inspectingQueryIndex < static_cast<int>(m_savedQueries.size()))
        ImGui::OpenPopup(inspectModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(920.0f, 620.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(640.0f, 420.0f), ImVec2(1920.0f, 1080.0f));

    if (!ImGui::BeginPopupModal(inspectModalTitle.c_str(), &m_showInspectQueryModal, ImGuiWindowFlags_None))
        return;

    if (m_inspectingQueryIndex >= 0 && m_inspectingQueryIndex < static_cast<int>(m_savedQueries.size()))
    {
        const auto &sq = m_savedQueries[m_inspectingQueryIndex];

        dizui::icons::drawIconLabel(ICON_LC_FILE_TEXT,
                                    (std::string(tr("explorer.query_prefix")) + " : " + sq.name).c_str(),
                                    ImVec4(0.35f, 0.75f, 1.0f, 1.0f));
        if (!sq.description.empty())
            ImGui::TextDisabled("%s", sq.description.c_str());
        ImGui::Separator();
        ImGui::Spacing();

        float bodyHeight = ImGui::GetContentRegionAvail().y - 45.0f;
        if (bodyHeight < 200.0f)
            bodyHeight = 200.0f;

        // Panneau gauche (58%) : Requête SQL générée, formatée et colorée
        float leftWidth = ImGui::GetContentRegionAvail().x * 0.58f;
        ImGui::BeginChild("InspectSqlPane", ImVec2(leftWidth, bodyHeight), true);
        ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.45f, 1.0f), "%s", tr("inspect_query.sql_section"));
        ImGui::Separator();
        ImGui::Spacing();

        std::string formattedSql = dizui::sql::formatRawSqlQuery(sq.sql);

        // Rend le texte brut transparent tout en conservant la sélection et le défilement natifs
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
        ImGui::InputTextMultiline("##InspectQuerySqlText", formattedSql.data(), formattedSql.size() + 1,
                                  ImVec2(-1.0f, -1.0f), ImGuiInputTextFlags_ReadOnly);
        ImGui::PopStyleColor();

        ImVec2 editorMin = ImGui::GetItemRectMin();
        ImVec2 editorMax = ImGui::GetItemRectMax();
        ImVec2 framePad = ImGui::GetStyle().FramePadding;

        float scrollX = 0.0f;
        float scrollY = 0.0f;
        if (ImGuiWindow *childWin = ImGui::FindWindowByName((std::string(ImGui::GetCurrentWindow()->Name) + "/##InspectQuerySqlText").c_str()))
        {
            scrollX = childWin->Scroll.x;
            scrollY = childWin->Scroll.y;
        }

        ImDrawList *drawList = ImGui::GetWindowDrawList();
        drawList->PushClipRect(editorMin, editorMax, true);

        ImVec2 textOrigin(editorMin.x + framePad.x - scrollX, editorMin.y + framePad.y - scrollY);
        dizui::sql::renderSqlSyntaxHighlightOverlay(
            drawList,
            textOrigin,
            formattedSql.c_str(),
            ImGui::GetFont(),
            ImGui::GetFontSize());

        drawList->PopClipRect();
        ImGui::EndChild();

        ImGui::SameLine();

        // Panneau droit (42%) : Schéma de sortie déduit
        ImGui::BeginChild("InspectSchemaPane", ImVec2(0.0f, bodyHeight), true);
        ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.25f, 1.0f), "%s (%d)",
                           tr("inspect_query.schema_section"), static_cast<int>(sq.outputSchema.size()));
        ImGui::Separator();
        ImGui::Spacing();

        if (sq.outputSchema.empty())
        {
            ImGui::TextDisabled("%s", tr("inspect_query.empty_schema"));
        }
        else if (ImGui::BeginTable("InspectQuerySchemaTable", 3, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollY))
        {
            ImGui::TableSetupColumn("#", ImGuiTableColumnFlags_WidthFixed, 32.0f);
            ImGui::TableSetupColumn(tr("reverse.col_name"), ImGuiTableColumnFlags_WidthStretch, 0.55f);
            ImGui::TableSetupColumn(tr("reverse.col_type"), ImGuiTableColumnFlags_WidthStretch, 0.45f);
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < sq.outputSchema.size(); ++i)
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextDisabled("%d", static_cast<int>(i + 1));
                ImGui::TableSetColumnIndex(1);
                ImGui::TextUnformatted(sq.outputSchema[i].name.c_str());
                ImGui::TableSetColumnIndex(2);
                ImGui::TextColored(ImVec4(0.45f, 0.80f, 0.50f, 1.0f), "%s", sq.outputSchema[i].dataType.c_str());
            }
            ImGui::EndTable();
        }
        ImGui::EndChild();

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (dizui::icons::button(ICON_LC_COPY, tr("ai.btn_copy_sql"), "###InspectCopySqlBtn", ImVec2(210.0f, 0.0f)))
        {
            std::snprintf(m_rawSqlEditorBuf.data(), m_rawSqlEditorBuf.size(), "%s", sq.sql.c_str());
            addConsoleLog(tr("cte_stack.log_sql_copied"), LogLevel::Info);
        }

        ImGui::SameLine();
        float availX = ImGui::GetContentRegionAvail().x;
        if (availX > 120.0f)
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + availX - 120.0f);

        if (ImGui::Button(tr("btn.close"), ImVec2(120.0f, 0.0f)))
        {
            m_showInspectQueryModal = false;
            m_inspectingQueryIndex = -1;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

void Application::renderDeleteQueryModal()
{
    std::string delQueryTitle = std::string(tr("delete_query.modal_title")) + "###DeleteQueryModal";
    if (m_showDeleteQueryModal)
        ImGui::OpenPopup(delQueryTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(440.0f, 160.0f), ImGuiCond_Once);
    if (!ImGui::BeginPopupModal(delQueryTitle.c_str(), &m_showDeleteQueryModal, ImGuiWindowFlags_NoResize))
        return;

    if (m_deletingQueryIndex >= 0 && m_deletingQueryIndex < static_cast<int>(m_savedQueries.size()))
        ImGui::TextWrapped("%s '%s' ?", tr("delete_query.confirm_msg"), m_savedQueries[m_deletingQueryIndex].name.c_str());

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 220.0f);
    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_showDeleteQueryModal = false;
        m_deletingQueryIndex = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.80f, 0.25f, 0.25f, 1.0f));
    if (ImGui::Button(tr("explorer.ctx_delete"), ImVec2(110.0f, 0.0f)))
    {
        if (m_deletingQueryIndex >= 0 && m_deletingQueryIndex < static_cast<int>(m_savedQueries.size()))
        {
            auto historyBefore = captureProjectHistorySnapshot();
            m_savedQueries.erase(m_savedQueries.begin() + m_deletingQueryIndex);
            recordProjectHistoryAction(tr("history.delete_query"), std::move(historyBefore));
        }
        m_showDeleteQueryModal = false;
        m_deletingQueryIndex = -1;
        ImGui::CloseCurrentPopup();
    }
    ImGui::PopStyleColor();
    ImGui::EndPopup();
}

void Application::renderQueryFolderModals()
{
    if (!m_activeProject)
        return;

    renderFolderNameModal(
        "explorer.new_folder_modal_title",
        "###CreateQueryFolderModal",
        "##NewQueryFolderInput",
        m_showCreateQueryFolderModal,
        m_newQueryFolderNameBuf,
        [this](const std::string &newName)
        {
            auto historyBefore = captureProjectHistorySnapshot();
            m_activeProject->createFolder(newName);
            recordProjectHistoryAction(tr("history.create_query_folder"), std::move(historyBefore));
        });

    renderFolderNameModal(
        "explorer.rename_folder_modal_title",
        "###RenameQueryFolderModal",
        "##RenQueryFolderInput",
        m_showRenameQueryFolderModal,
        m_renameQueryFolderBuf,
        [this](const std::string &newName)
        {
            auto historyBefore = captureProjectHistorySnapshot();
            m_activeProject->renameFolder(m_renamingQueryFolderOldName, newName);
            for (auto &sq : m_savedQueries)
            {
                if (sq.folder == m_renamingQueryFolderOldName)
                    sq.folder = newName;
            }
            recordProjectHistoryAction(tr("history.rename_query_folder"), std::move(historyBefore));
        });
}
