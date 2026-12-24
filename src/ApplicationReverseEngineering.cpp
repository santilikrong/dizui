#include "Application.hpp"
#include <Localization.hpp>
#include "IconStyle.hpp"
#include <algorithm>
#include <cctype>
#include <tuple>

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

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##TableSearchFilter", tr("reverse.filter_hint"),
                             m_reverseTableFilterBuf, IM_ARRAYSIZE(m_reverseTableFilterBuf));
    ImGui::Spacing();

    std::vector<const std::string *> filteredTables;
    filteredTables.reserve(m_cachedTables.size());
    std::string filterStr(m_reverseTableFilterBuf);
    std::transform(filterStr.begin(), filterStr.end(), filterStr.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

    for (const auto &tbl : m_cachedTables)
    {
        if (filterStr.empty())
        {
            filteredTables.push_back(&tbl);
            continue;
        }
        std::string lowerTbl = tbl;
        std::transform(lowerTbl.begin(), lowerTbl.end(), lowerTbl.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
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

    if (!m_reverseModalConn || m_reverseLastGateway != m_selectedGateway || m_reverseLastEnv != m_selectedContext)
    {
        m_reverseLastGateway = m_selectedGateway;
        m_reverseLastEnv = m_selectedContext;
        m_reverseModalConn.reset();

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
                m_reverseModalConn = std::make_shared<cppsqlx::Connection>(phys.toConnectionString());
                std::ignore = m_reverseModalConn->connect();
            }
        }
    }

    if (!m_reverseModalConn || !m_reverseModalConn->isConnected())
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

    cppsqlx::DatabaseMetadata metaDiscover(m_reverseModalConn);
    if (m_cachedSchemas.empty())
    {
        if (auto schemaRes = metaDiscover.getSchemas())
            m_cachedSchemas = std::move(*schemaRes);
    }

    const float childPanelHeight = ImMax(150.0f, ImGui::GetContentRegionAvail().y - 45.0f);
    renderReverseTablesPanel(metaDiscover, childPanelHeight);
    ImGui::SameLine();
    renderReverseStructurePanel(childPanelHeight);

    ImGui::Separator();

    std::vector<std::string> targetsToImport(m_reverseCheckedObjects.begin(), m_reverseCheckedObjects.end());
    if (targetsToImport.empty() && !m_reverseSelectedObject.empty())
        targetsToImport.push_back(m_reverseSelectedObject);

    const bool canImport = (!targetsToImport.empty() && m_activeProject != nullptr);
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
            if (auto datasetRes = factory.createFromDatabase(*m_reverseModalConn, tblName, m_reverseSelectedSchema))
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
