#include "Application.hpp"
#include <Localization.hpp>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include "SqlFunctionsCatalog.hpp"
#include <cppsqlx/sqlliterals.hpp>
#include <cppsqlx/sqljoinexpressionbuilder.hpp>
#include <imgui_node_editor.h>
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <GLFW/glfw3.h>

namespace ed = ax::NodeEditor;
using namespace cppsqlx::literals;

namespace
{
    struct FormulaCursorState
    {
        int cursorPos = 0;
        int pendingCursorPos = -1;
        bool needsRefocus = false;
    };

    template <size_t N>
    void copyStringToBuffer(char (&dst)[N], const std::string &src)
    {
        std::snprintf(dst, N, "%s", src.c_str());
    }

    int formulaCursorCallback(ImGuiInputTextCallbackData *data)
    {
        auto *state = static_cast<FormulaCursorState *>(data->UserData);
        if (!state)
            return 0;

        if (state->pendingCursorPos >= 0)
        {
            int targetPos = std::clamp(state->pendingCursorPos, 0, data->BufTextLen);
            data->CursorPos = targetPos;
            data->SelectionStart = targetPos;
            data->SelectionEnd = targetPos;
            state->pendingCursorPos = -1;
        }
        else
        {
            state->cursorPos = data->CursorPos;
        }
        return 0;
    }

    template <size_t N>
    void insertSqlSnippet(char (&buf)[N], FormulaCursorState &state, const std::string &snippet)
    {
        std::string currentText(buf);
        int insertPos = std::clamp(state.cursorPos, 0, static_cast<int>(currentText.size()));
        currentText.insert(insertPos, snippet);

        if (currentText.size() >= N)
            return;

        std::snprintf(buf, N, "%s", currentText.c_str());

        if (size_t emptyParens = snippet.find("()"); emptyParens != std::string::npos)
            state.pendingCursorPos = insertPos + static_cast<int>(emptyParens) + 1;
        else if (size_t emptyQuotes = snippet.find("''"); emptyQuotes != std::string::npos)
            state.pendingCursorPos = insertPos + static_cast<int>(emptyQuotes) + 1;
        else
            state.pendingCursorPos = insertPos + static_cast<int>(snippet.size());

        state.cursorPos = state.pendingCursorPos;
        state.needsRefocus = true;
    }

    std::string stripColumnQualifier(const std::string &columnName)
    {
        if (auto dot = columnName.find('.'); dot != std::string::npos)
            return columnName.substr(dot + 1);
        return columnName;
    }

    void replaceSqlQualifier(std::string &text, const std::string &oldPrefixName, const std::string &newPrefixName)
    {
        std::string target = oldPrefixName + ".";
        std::string replacement = newPrefixName + ".";
        size_t pos = 0;
        while ((pos = text.find(target, pos)) != std::string::npos)
        {
            bool validBoundary = (pos == 0) ||
                                 (!std::isalnum(static_cast<unsigned char>(text[pos - 1])) && text[pos - 1] != '_');
            if (validBoundary)
            {
                text.replace(pos, target.length(), replacement);
                pos += replacement.length();
            }
            else
            {
                pos += target.length();
            }
        }
    }

}

bool Application::hasInvalidQueryParameter() const
{
    return std::any_of(m_visualQueryPredicates.begin(), m_visualQueryPredicates.end(), [](const auto &predicate)
                       { return predicate.useParameter && predicate.parameterName.empty(); });
}

const Application::SavedQuery *Application::findSavedQuery(const std::string &queryName) const
{
    for (const auto &sq : m_savedQueries)
    {
        if (sq.name == queryName)
            return &sq;
    }
    return nullptr;
}

std::string Application::resolvePinQualifiedName(uintptr_t pinId, const std::string &fallback) const
{
    uintptr_t nodeId = pinId / 1000;
    size_t rawOffset = pinId % 1000;
    size_t colIdx = (rawOffset >= 500) ? (rawOffset - 500) : rawOffset;

    for (const auto &node : m_visualQueryNodes)
    {
        if (node.id != nodeId)
            continue;

        std::string prefix = node.alias.empty() ? "" : (node.alias + ".");

        if (node.isCTE)
        {
            if (const SavedQuery *sq = findSavedQuery(node.datasetName);
                sq && colIdx < sq->outputSchema.size())
            {
                return prefix + sq->outputSchema[colIdx].name;
            }
        }
        else if (m_activeProject && m_activeProject->datasets().contains(node.datasetName))
        {
            const auto &ds = m_activeProject->datasets().at(node.datasetName);
            if (ds.columns().contains(colIdx))
                return prefix + ds.columns().at(colIdx).name();
        }
    }
    return fallback;
}

void Application::renderQueryEditor()
{
    float totalAvailableHeight = ImGui::GetContentRegionAvail().y - 25.0f;
    if (m_queryVisualHeight <= 10.0f || m_queryVisualHeight > totalAvailableHeight)
        m_queryVisualHeight = totalAvailableHeight * 0.333f;

    float minimumZoneHeight = 100.0f;

    renderQueryEditorToolbar();
    ImGui::Separator();

    float canvasHeight = ImGui::GetContentRegionAvail().y;
    if (canvasHeight < 100.0f)
        canvasHeight = 100.0f;

    renderQueryCanvas(canvasHeight);

    // Splitter horizontal redimensionnable
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, 2.0f));
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.15f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.3f, 0.75f, 1.0f, 0.8f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
    ImGui::Button("##VisualSplitterBar", ImVec2(-1.0f, 4.0f));
    if (ImGui::IsItemActive())
    {
        m_queryVisualHeight -= ImGui::GetIO().MouseDelta.y;
        m_queryVisualHeight = ImClamp(m_queryVisualHeight, minimumZoneHeight, totalAvailableHeight - minimumZoneHeight);
    }
    ImGui::PopStyleColor(3);
    ImGui::PopStyleVar();

    renderQueryModals();
    renderSqlPreviewModal();
    renderSaveQueryModal();
    renderQueryParameterModal();
}

void Application::renderQueryEditorToolbar()
{
    ImGui::BeginChild("QueryEditorHeaderBandeau", ImVec2(-1.0f, 45.0f), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    ImGui::AlignTextToFramePadding();
    ImGui::SetCursorPosY((45.0f - ImGui::GetTextLineHeight()) * 0.5f);
    ImGui::TextDisabled("%s", tr("designer.header_title"));

    float availableWidth = ImGui::GetContentRegionAvail().x;
    float actionsZoneWidth = (32.0f * 5) + 32.0f;
    float actionsX = availableWidth - actionsZoneWidth;
    float targetButtonsY = (45.0f - 28.0f) * 0.5f;

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.40f, 0.40f, 0.40f, 0.35f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.50f, 0.50f, 0.50f, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 0.85f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);

    // 0: Recentrer la caméra sur le graphe
    ImGui::SetCursorPosX(actionsX);
    ImGui::SetCursorPosY(targetButtonsY);
    if (dizui::icons::button(ICON_LC_MAXIMIZE_2, "", "###QueryRecenter", ImVec2(32.0f, 28.0f)))
    {
        ed::SetCurrentEditor(m_queryContext);
        ed::NavigateToContent();
        ed::SetCurrentEditor(nullptr);
    }
    ImGui::SetItemTooltip("Recentrer la vue sur le graphe (Zoom / Pan)");

    // 1: Visualiser le SQL généré
    ImGui::SameLine();
    ImGui::SetCursorPosY(targetButtonsY);
    if (dizui::icons::button(ICON_LC_SEARCH, "", "###QueryPreview", ImVec2(32.0f, 28.0f)))
    {
        m_compiledSQLPreview = compileVisualGraphToSQL();
        m_showSQLPreviewModal = true;
    }
    ImGui::SetItemTooltip("Visualiser le code SQL textuel généré");

    // 2: Enregistrer la requête dans le projet
    ImGui::SameLine();
    ImGui::SetCursorPosY(targetButtonsY);
    if (dizui::icons::button(ICON_LC_PLUS_CIRCLE, "", "###QuerySave", ImVec2(32.0f, 28.0f)))
        m_showSaveQueryModal = true;
    ImGui::SetItemTooltip("Enregistrer cette requête dans le catalogue du projet");

    // 3: Effacer le canevas
    ImGui::SameLine();
    ImGui::SetCursorPosY(targetButtonsY);
    if (dizui::icons::button(ICON_LC_TRASH, "", "###QueryClear", ImVec2(32.0f, 28.0f)))
    {
        const bool hasCanvasState = !m_visualQueryNodes.empty() || !m_visualQueryLinks.empty() ||
                                    !m_visualQueryPredicates.empty() || !m_projectionItems.empty() || m_hasProjectionNode;
        auto historyBefore = hasCanvasState ? std::optional<ProjectHistorySnapshot>(captureProjectHistorySnapshot()) : std::nullopt;
        m_visualQueryNodes.clear();
        m_visualQueryLinks.clear();
        m_visualQueryPredicates.clear();
        m_queryResultHeaders.clear();
        m_queryResultRows.clear();
        m_executionError.clear();
        std::memset(m_saveQueryNameBuf, 0, sizeof(m_saveQueryNameBuf));
        std::memset(m_saveQueryDescBuf, 0, sizeof(m_saveQueryDescBuf));
        m_projectionItems.clear();
        m_hasProjectionNode = false;
        if (historyBefore)
            recordProjectHistoryAction(tr("history.clear_query_canvas"), std::move(*historyBefore));
    }
    ImGui::SetItemTooltip("Effacer intégralement le canevas et réinitialiser l'espace");

    // 4: Exécuter la requête
    ImGui::SameLine();
    ImGui::SetCursorPosY(targetButtonsY);
    if (dizui::icons::button(ICON_LC_PLAY, "", "###QueryRun", ImVec2(32.0f, 28.0f)))
    {
        if (hasInvalidQueryParameter())
        {
            m_queryResultRows.clear();
            m_executionError = tr("where_modal.parameter_required");
            m_showQueryResultsPanel = true;
            m_focusQueryResultsTab = true;
        }
        else
        {
            m_pendingParameterizedQuerySql = compileVisualGraphToSQL();
            if (m_compiledQueryParameterNames.empty())
                executeVisualQuery(m_pendingParameterizedQuerySql);
            else
            {
                m_queryParameterValueBuffers.assign(m_compiledQueryParameterNames.size(), {});
                m_showQueryParameterModal = true;
            }
        }
    }
    ImGui::SetItemTooltip("Exécuter la requête (Interroger PostgreSQL)");

    ImGui::PopStyleVar(1);
    ImGui::PopStyleColor(4);
    ImGui::EndChild();
}

void Application::renderSqlPreviewModal()
{
    if (m_showSQLPreviewModal)
        ImGui::OpenPopup("Aperçu de la Requête Compilée");

    ImGui::SetNextWindowSize(ImVec2(750.0f, 400.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(500.0f, 250.0f), ImVec2(1600.0f, 900.0f));

    if (!ImGui::BeginPopupModal("Aperçu de la Requête Compilée", &m_showSQLPreviewModal, ImGuiWindowFlags_None))
        return;

    dizui::icons::drawIconLabel(ICON_LC_BOX, "Code SQL natif généré via cppsqlx", ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    if (m_compiledSQLPreview.empty())
    {
        ImGui::TextDisabled("Le graphe visuel actuel est vide ou n'a généré aucune instruction valide.");
    }
    else
    {
        float textAreaHeight = ImGui::GetContentRegionAvail().y - 45.0f;
        ImGui::InputTextMultiline("##SQLCodePreviewArea",
                                  const_cast<char *>(m_compiledSQLPreview.c_str()), m_compiledSQLPreview.length() + 1,
                                  ImVec2(-1.0f, textAreaHeight), ImGuiInputTextFlags_ReadOnly);
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + availX - 120.0f);
    if (ImGui::Button("Fermer", ImVec2(120.0f, 0.0f)))
    {
        m_showSQLPreviewModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

std::vector<cppsqlx::ColumnMetadata> Application::deduceQueryOutputSchema(const std::string &compiledSql)
{
    std::vector<cppsqlx::ColumnMetadata> deducedSchema;

    if (m_activeProject && m_activeProject->logicalConnections().contains(m_selectedGateway))
    {
        const auto &gw = m_activeProject->logicalConnections().at(m_selectedGateway);
        if (gw.environments().contains(m_selectedContext))
        {
            const auto &phys = gw.environments().at(m_selectedContext);
            auto probeConn = std::make_shared<cppsqlx::Connection>(phys.toConnectionString());
            if (probeConn->connect().has_value())
            {
                cppsqlx::DatabaseMetadata meta(probeConn);
                auto structRes = meta.getQueryStructure(compiledSql);
                if (structRes.has_value())
                    return std::move(structRes.value());

                m_executionError = structRes.error();
            }
        }
    }

    // Repli local depuis les projections du graphe
    for (const auto &proj : m_projectionItems)
    {
        cppsqlx::ColumnMetadata cm;
        cm.name = proj.alias.empty() ? proj.sqlExpression : proj.alias;
        cm.dataType = proj.isCustomExpression ? "expr" : "any";
        cm.isNullable = true;
        cm.isPrimaryKey = false;
        deducedSchema.push_back(std::move(cm));
    }
    return deducedSchema;
}

nlohmann::json Application::captureVisualQueryState() const
{
    nlohmann::json vState;
    ed::SetCurrentEditor(m_queryContext);

    vState["nodes"] = nlohmann::json::array();
    for (const auto &n : m_visualQueryNodes)
    {
        ImVec2 pos = ed::GetNodePosition(n.id);
        vState["nodes"].push_back({{"id", n.id},
                                   {"datasetName", n.datasetName},
                                   {"x", pos.x},
                                   {"y", pos.y},
                                   {"alias", n.alias},
                                   {"selectedColumns", n.selectedColumns},
                                   {"isCTE", n.isCTE}});
    }

    vState["links"] = nlohmann::json::array();
    for (const auto &l : m_visualQueryLinks)
    {
        ImVec2 joinPos = ed::GetNodePosition(l.centralNodeId);

        nlohmann::json condsArray = nlohmann::json::array();
        for (const auto &cond : l.conditions)
        {
            condsArray.push_back({{"startPinId", cond.startPinId},
                                  {"endPinId", cond.endPinId},
                                  {"leftFieldName", cond.leftFieldName},
                                  {"rightFieldName", cond.rightFieldName},
                                  {"op", static_cast<int>(cond.op)}});
        }

        vState["links"].push_back({{"id", l.id},
                                   {"startPinId", l.startPinId},
                                   {"endPinId", l.endPinId},
                                   {"centralNodeId", l.centralNodeId},
                                   {"leftPinId", l.leftPinId},
                                   {"rightPinId", l.rightPinId},
                                   {"type", static_cast<int>(l.type)},
                                   {"leftFieldName", l.leftFieldName},
                                   {"rightFieldName", l.rightFieldName},
                                   {"op", static_cast<int>(l.op)},
                                   {"joinX", joinPos.x},
                                   {"joinY", joinPos.y},
                                   {"isSetOperation", l.isSetOperation},
                                   {"setOp", static_cast<int>(l.setOp)},
                                   {"conditions", std::move(condsArray)}});
    }

    vState["predicates"] = nlohmann::json::array();
    for (const auto &p : m_visualQueryPredicates)
    {
        ImVec2 pPos = ed::GetNodePosition(p.id);
        vState["predicates"].push_back({{"id", p.id},
                                        {"x", pPos.x},
                                        {"y", pPos.y},
                                        {"inputPinId", p.inputPinId},
                                        {"outputPinId", p.outputPinId},
                                        {"targetColumn", p.targetColumn},
                                        {"op", static_cast<int>(p.op)},
                                        {"value", p.value},
                                        {"connectedSrcPinId", p.connectedSrcPinId},
                                        {"useParameter", p.useParameter},
                                        {"parameterName", p.parameterName},
                                        {"isCustomExpression", p.isCustomExpression},
                                        {"customSqlCondition", p.customSqlCondition}});
    }

    vState["projections"] = nlohmann::json::array();
    for (const auto &proj : m_projectionItems)
    {
        vState["projections"].push_back({{"id", proj.id},
                                         {"alias", proj.alias},
                                         {"sqlExpression", proj.sqlExpression},
                                         {"isAggregate", proj.isAggregate},
                                         {"isCustomExpression", proj.isCustomExpression},
                                         {"sourceNodeId", proj.sourceNodeId},
                                         {"isWindowFunction", proj.isWindowFunction}});
    }

    vState["hasProjectionNode"] = m_hasProjectionNode;
    if (m_hasProjectionNode)
    {
        ImVec2 projPos = ed::GetNodePosition(99000);
        vState["projectionX"] = projPos.x;
        vState["projectionY"] = projPos.y;
    }

    ed::SetCurrentEditor(nullptr);
    return vState;
}

void Application::renderSaveQueryModal()
{
    if (m_showSaveQueryModal)
        ImGui::OpenPopup("Enregistrer la requête dans le Projet");

    ImGui::SetNextWindowSize(ImVec2(460.0f, 240.0f), ImGuiCond_Once);
    if (!ImGui::BeginPopupModal("Enregistrer la requête dans le Projet", &m_showSaveQueryModal, ImGuiWindowFlags_NoResize))
        return;

    dizui::icons::drawIconLabel(ICON_LC_FOLDER_OPEN, "Ajout au catalogue des requêtes", ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::Text("Nom de la requête :");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputText("##QueryNameInput", m_saveQueryNameBuf, IM_ARRAYSIZE(m_saveQueryNameBuf));

    ImGui::Spacing();
    ImGui::Text("Description / Métadonnées :");
    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextMultiline("##QueryDescInput", m_saveQueryDescBuf, IM_ARRAYSIZE(m_saveQueryDescBuf), ImVec2(-1.0f, 60.0f));

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);

    if (ImGui::Button("Annuler", ImVec2(100.0f, 0.0f)))
    {
        m_showSaveQueryModal = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();

    bool canSaveQuery = (std::strlen(m_saveQueryNameBuf) > 0) && !hasInvalidQueryParameter();
    if (!canSaveQuery)
        ImGui::BeginDisabled();

    if (ImGui::Button("Enregistrer", ImVec2(120.0f, 0.0f)))
    {
        m_executionError.clear();

        std::string qName(m_saveQueryNameBuf);
        std::string qDesc(m_saveQueryDescBuf);

        cppsqlx::SelectQuery compiledSelect = compileVisualGraphToSelectQuery();
        std::string compiledSql = compiledSelect.toSQL();
        nlohmann::json compiledJson = compiledSelect.toJSON();
        auto deducedSchema = deduceQueryOutputSchema(compiledSql);
        nlohmann::json vState = captureVisualQueryState();

        SavedQuery updatedQuery{
            qName,
            qDesc,
            compiledSql,
            std::move(vState),
            std::move(compiledJson),
            std::move(deducedSchema),
            ""};
        updatedQuery.parameterNames = m_compiledQueryParameterNames;

        auto it = std::find_if(m_savedQueries.begin(), m_savedQueries.end(),
                               [&qName](const SavedQuery &q)
                               { return q.name == qName; });
        auto historyBefore = captureProjectHistorySnapshot();
        if (it != m_savedQueries.end())
        {
            updatedQuery.folder = it->folder;
            *it = std::move(updatedQuery);
        }
        else
        {
            m_savedQueries.push_back(std::move(updatedQuery));
        }
        recordProjectHistoryAction(tr("history.save_query"), std::move(historyBefore));

        m_showSaveQueryModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!canSaveQuery)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderQueryParameterModal()
{
    if (m_showQueryParameterModal)
        ImGui::OpenPopup(tr("query_params.title"));

    ImGui::SetNextWindowSize(ImVec2(480.0f, 160.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(tr("query_params.title"), &m_showQueryParameterModal, ImGuiWindowFlags_AlwaysAutoResize))
        return;

    ImGui::TextDisabled("%s", tr("query_params.hint"));
    ImGui::Separator();
    for (size_t i = 0; i < m_compiledQueryParameterNames.size(); ++i)
    {
        if (i >= m_queryParameterValueBuffers.size())
            m_queryParameterValueBuffers.emplace_back();
        ImGui::PushID(static_cast<int>(i));
        ImGui::TextUnformatted(m_compiledQueryParameterNames[i].c_str());
        ImGui::SetNextItemWidth(300.0f);
        ImGui::InputText("##value", m_queryParameterValueBuffers[i].data(), m_queryParameterValueBuffers[i].size());
        ImGui::PopID();
    }

    ImGui::Separator();
    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_showQueryParameterModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button(tr("query_params.run"), ImVec2(120.0f, 0.0f)))
    {
        std::vector<std::string> values;
        values.reserve(m_queryParameterValueBuffers.size());
        for (const auto &buffer : m_queryParameterValueBuffers)
            values.emplace_back(buffer.data());
        executeVisualQuery(m_pendingParameterizedQuerySql, values);
        m_showQueryParameterModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

void Application::renderQueryCanvas(float canvas_height)
{
    ImGui::BeginChild("QueryNodeCanvasZone", ImVec2(-1.0f, canvas_height), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);

    handleCanvasInteraction();

    ed::SetCurrentEditor(m_queryContext);
    ed::Begin("QueryCanvas");

    renderCanvasDatasetNodes();
    renderCanvasFilterNodes();
    renderCanvasJoinNodes();
    renderCanvasProjectionNode();
    handleCanvasActions();

    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ed::GetHoveredNode().Get() != 0)
        m_pendingQueryMoveHistory = captureProjectHistorySnapshot();
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && m_pendingQueryMoveHistory)
    {
        ProjectHistorySnapshot before = std::move(*m_pendingQueryMoveHistory);
        m_pendingQueryMoveHistory.reset();
        const ProjectHistorySnapshot after = captureProjectHistorySnapshot();
        if (before.activeQueryState != after.activeQueryState)
            recordProjectHistoryAction(tr("history.move_query_node"), std::move(before));
    }

    if (m_needsQueryCentering && !m_visualQueryNodes.empty())
    {
        ed::NavigateToContent(0.0f);
        m_needsQueryCentering = false;
    }

    ed::End();
    ed::SetCurrentEditor(nullptr);

    if (!m_pendingCtePreviewName.empty())
    {
        std::string target = m_pendingCtePreviewName;
        m_pendingCtePreviewName.clear();
        openCtePreviewModal(target);
    }

    ImGui::EndChild();
}

void Application::renderQueryResultTable(float bottom_zone_height)
{
    ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg

                                 | ImGuiTableFlags_ScrollY | ImGuiTableFlags_ScrollX | ImGuiTableFlags_Resizable;

    // Empêche le BeginChild parent d'intercepter le défilement à la place de la table
    ImGui::BeginChild("VisualResultTableZone", ImVec2(-1.0f, bottom_zone_height), false,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    if (!m_executionError.empty())
    {
        dizui::icons::drawIconLabel(ICON_LC_ALERT_CIRCLE, m_executionError.c_str(), ImVec4(0.9f, 0.3f, 0.3f, 1.0f));
    }
    else if (m_queryResultRows.empty())
    {
        ImGui::TextDisabled("%s", tr("results.empty_hint"));
    }
    else if (ImGui::BeginTable("VisualSQLResultTable", static_cast<int>(m_queryResultHeaders.size()),
                               tableFlags, ImGui::GetContentRegionAvail()))
    {
        // Fige 0 colonne à gauche et 1 ligne en haut (les en-têtes)
        ImGui::TableSetupScrollFreeze(0, 1);

        for (const auto &header : m_queryResultHeaders)
            ImGui::TableSetupColumn(header.c_str());
        ImGui::TableHeadersRow();

        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(m_queryResultRows.size()));
        while (clipper.Step())
        {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row)
            {
                const auto &rowData = m_queryResultRows[row];
                ImGui::TableNextRow();
                for (int col = 0; col < static_cast<int>(rowData.size()); ++col)
                {
                    ImGui::TableSetColumnIndex(col);
                    ImGui::TextUnformatted(rowData[col].c_str());
                }
            }
        }

        ImGui::EndTable();
    }
    ImGui::EndChild();
}

void Application::renderQueryResultsPanel()
{
    if (!m_showQueryResultsPanel)
        return;

    if (ImGui::FindWindowByName("Console & Journaux d'Exécution###ConsoleBottomPanel") && m_consoleDockId != 0)
        ImGui::SetNextWindowDockID(m_consoleDockId, ImGuiCond_FirstUseEver);

    if (m_focusQueryResultsTab)
    {
        ImGui::SetNextWindowFocus();
        m_focusQueryResultsTab = false;
    }

    // État de sélection rectangulaire (ligne/colonne de départ et de fin)
    static int s_selStartRow = -1, s_selStartCol = -1;
    static int s_selEndRow = -1, s_selEndCol = -1;
    static bool s_isDragging = false;
    static int s_ctxRow = -1, s_ctxCol = -1;

    // Réinitialise la sélection si elle dépasse la taille actuelle des résultats
    if (s_selStartRow >= static_cast<int>(m_queryResultRows.size()) ||
        s_selEndRow >= static_cast<int>(m_queryResultRows.size()) ||
        s_selStartCol >= static_cast<int>(m_queryResultHeaders.size()) ||
        s_selEndCol >= static_cast<int>(m_queryResultHeaders.size()))
    {
        s_selStartRow = s_selStartCol = s_selEndRow = s_selEndCol = -1;
        s_isDragging = false;
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        s_isDragging = false;

    auto buildSelectionTSV = [&]() -> std::string
    {
        if (s_selStartRow < 0 || s_selStartCol < 0 || s_selEndRow < 0 || s_selEndCol < 0)
            return "";

        int rMin = std::min(s_selStartRow, s_selEndRow);
        int rMax = std::max(s_selStartRow, s_selEndRow);
        int cMin = std::min(s_selStartCol, s_selEndCol);
        int cMax = std::max(s_selStartCol, s_selEndCol);

        std::string out;
        for (int r = rMin; r <= rMax && r < static_cast<int>(m_queryResultRows.size()); ++r)
        {
            if (r > rMin)
                out += '\n';
            const auto &row = m_queryResultRows[r];
            for (int c = cMin; c <= cMax && c < static_cast<int>(m_queryResultHeaders.size()); ++c)
            {
                if (c > cMin)
                    out += '\t';
                out += (c < static_cast<int>(row.size())) ? row[c] : "NULL";
            }
        }
        return out;
    };

    ImGui::SetNextWindowSize(ImVec2(800.0f, 200.0f), ImGuiCond_FirstUseEver);
    std::string panelTitle = std::string(tr("panel.results")) + "###ResultsBottomPanel";
    if (ImGui::Begin(panelTitle.c_str(), nullptr))
    {
        if (!m_executionError.empty())
        {
            dizui::icons::drawIconLabel(ICON_LC_ALERT_TRIANGLE,
                                        (std::string(tr("results.sql_error")) + " : " + m_executionError).c_str(),
                                        ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
        }
        else if (m_queryResultHeaders.empty() || m_queryResultRows.empty())
        {
            ImGui::TextDisabled("%s", tr("results.empty_hint"));
        }
        else
        {
            ImGui::TextDisabled("%d %s", static_cast<int>(m_queryResultRows.size()), tr("results.rows_returned"));
            ImGui::Separator();

            // Support du raccourci Ctrl+C / Cmd+C lorsque la fenêtre des résultats a le focus
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C))
            {
                std::string tsv = buildSelectionTSV();
                if (!tsv.empty())
                    ImGui::SetClipboardText(tsv.c_str());
            }

            ImGuiTableFlags tableFlags = ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                                         ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX |
                                         ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit;

            if (ImGui::BeginTable("VisualQueryResultsTable", static_cast<int>(m_queryResultHeaders.size()),
                                  tableFlags, ImVec2(0.0f, 0.0f)))
            {
                ImGui::TableSetupScrollFreeze(0, 1);

                for (const auto &header : m_queryResultHeaders)
                    ImGui::TableSetupColumn(header.c_str());
                ImGui::TableHeadersRow();

                int rMin = std::min(s_selStartRow, s_selEndRow);
                int rMax = std::max(s_selStartRow, s_selEndRow);
                int cMin = std::min(s_selStartCol, s_selEndCol);
                int cMax = std::max(s_selStartCol, s_selEndCol);

                ImGuiListClipper clipper;
                clipper.Begin(static_cast<int>(m_queryResultRows.size()));
                while (clipper.Step())
                {
                    for (int rowIdx = clipper.DisplayStart; rowIdx < clipper.DisplayEnd; ++rowIdx)
                    {
                        ImGui::TableNextRow();
                        const auto &row = m_queryResultRows[rowIdx];

                        for (size_t colIdx = 0; colIdx < m_queryResultHeaders.size(); ++colIdx)
                        {
                            int c = static_cast<int>(colIdx);
                            ImGui::TableSetColumnIndex(c);

                            bool isNull = (colIdx >= row.size());
                            const char *cellText = isNull ? "NULL" : row[colIdx].c_str();

                            bool isSelected = (s_selStartRow >= 0 &&
                                               rowIdx >= rMin && rowIdx <= rMax &&
                                               c >= cMin && c <= cMax);

                            ImGui::PushID(rowIdx * 10000 + c);

                            if (isNull)
                                ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));

                            ImGui::Selectable(cellText, isSelected, ImGuiSelectableFlags_AllowOverlap);

                            if (isNull)
                                ImGui::PopStyleColor();

                            // Début de sélection au clic gauche
                            if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                            {
                                s_selStartRow = s_selEndRow = rowIdx;
                                s_selStartCol = s_selEndCol = c;
                                s_isDragging = true;
                            }
                            // Extension de la sélection pendant le glisser-déposer
                            else if (s_isDragging && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                                     ImGui::IsMouseDown(ImGuiMouseButton_Left))
                            {
                                s_selEndRow = rowIdx;
                                s_selEndCol = c;
                            }

                            // Clic droit sur la cellule : si hors sélection, sélectionne cette cellule
                            if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                            {
                                s_ctxRow = rowIdx;
                                s_ctxCol = c;
                                if (!isSelected)
                                {
                                    s_selStartRow = s_selEndRow = rowIdx;
                                    s_selStartCol = s_selEndCol = c;
                                }
                            }

                            // Menu contextuel au clic droit
                            if (ImGui::BeginPopupContextItem("##CellContextMenu"))
                            {
                                if (ImGui::MenuItem("Copier la sélection", "Ctrl+C"))
                                {
                                    std::string tsv = buildSelectionTSV();
                                    if (!tsv.empty())
                                        ImGui::SetClipboardText(tsv.c_str());
                                }
                                if (ImGui::MenuItem("Copier la cellule"))
                                {
                                    ImGui::SetClipboardText(cellText);
                                }
                                if (ImGui::MenuItem("Copier la ligne entière"))
                                {
                                    std::string rowStr;
                                    for (size_t i = 0; i < m_queryResultHeaders.size(); ++i)
                                    {
                                        if (i > 0)
                                            rowStr += '\t';
                                        rowStr += (i < row.size()) ? row[i] : "NULL";
                                    }
                                    ImGui::SetClipboardText(rowStr.c_str());
                                }
                                ImGui::EndPopup();
                            }

                            ImGui::PopID();
                        }
                    }
                }
                clipper.End();
                ImGui::EndTable();
            }
        }
    }
    ImGui::End();
}

void Application::handleCanvasInteraction()
{
    if (!ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) || !ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        return;

    const ImGuiPayload *payload = ImGui::GetDragDropPayload();
    if (!payload)
        return;

    ed::SetCurrentEditor(m_queryContext);
    ImVec2 canvasPos = ed::ScreenToCanvas(ImGui::GetMousePos());

    if (std::strcmp(payload->DataType, "DND_DATASET_NODE") == 0)
    {
        auto historyBefore = captureProjectHistorySnapshot();
        std::string datasetName = static_cast<const char *>(payload->Data);
        uintptr_t newId = m_visualQueryNodes.size() + 100;
        m_visualQueryNodes.push_back(VisualQueryNode{newId, datasetName, canvasPos, true, datasetName, {}, false});
        recordProjectHistoryAction(tr("history.add_query_node"), std::move(historyBefore));
    }
    else if (std::strcmp(payload->DataType, "DND_CTE_QUERY_NODE") == 0)
    {
        auto historyBefore = captureProjectHistorySnapshot();
        std::string cteName = static_cast<const char *>(payload->Data);
        uintptr_t newId = m_visualQueryNodes.size() + 100;
        std::string defaultAlias = "cte_" + std::to_string(newId);
        m_visualQueryNodes.push_back(VisualQueryNode{newId, cteName, canvasPos, true, defaultAlias, {}, true});
        recordProjectHistoryAction(tr("history.add_query_node"), std::move(historyBefore));
    }
    else if (std::strcmp(payload->DataType, "DND_PREDICATE_NODE") == 0)
    {
        // Un seul nœud Filtre [WHERE] autorisé par requête
        if (!m_visualQueryPredicates.empty())
        {
            m_editingPredicate = &m_visualQueryPredicates.front();
            m_showPredicateModal = true;
        }
        else
        {
            auto historyBefore = captureProjectHistorySnapshot();
            uintptr_t newPredId = 200;
            m_visualQueryPredicates.push_back(VisualQueryPredicate{
                newPredId, canvasPos, true,
                newPredId + 500000, newPredId + 550000,
                tr("common.choose_placeholder"), cppsqlx::SQLOperator::Equal, "", 0});
            recordProjectHistoryAction(tr("history.add_query_node"), std::move(historyBefore));
        }
    }

    ed::SetCurrentEditor(nullptr);
}

void Application::handleCanvasActions()
{
    if (ed::BeginCreate())
    {
        ed::PinId startPinId, endPinId;
        if (ed::QueryNewLink(&startPinId, &endPinId))
        {
            uintptr_t pinSrc = startPinId.Get();
            uintptr_t pinDst = endPinId.Get();
            bool srcIsFilter = (pinSrc >= 500000);
            bool dstIsFilter = (pinDst >= 500000);
            ImVec4 wireColor = (srcIsFilter || dstIsFilter) ? ImVec4(1.0f, 1.0f, 1.0f, 1.0f) : ImVec4(1.0f, 0.8f, 0.2f, 1.0f);

            if (ed::AcceptNewItem(wireColor, 2.5f))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                if (srcIsFilter || dstIsFilter)
                {
                    uintptr_t tablePin = srcIsFilter ? pinDst : pinSrc;
                    uintptr_t filterPin = srcIsFilter ? pinSrc : pinDst;
                    uintptr_t filterNodeId = (filterPin >= 550000) ? (filterPin - 550000) : (filterPin - 500000);
                    std::string columnName = resolvePinQualifiedName(tablePin, "colonne");

                    for (auto &pred : m_visualQueryPredicates)
                    {
                        if (pred.id == filterNodeId)
                        {
                            pred.connectedSrcPinId = tablePin;
                            pred.targetColumn = columnName;
                        }
                    }
                    recordProjectHistoryAction(tr("history.connect_query_nodes"), std::move(historyBefore));
                }
                else
                {
                    uintptr_t srcNodeId = pinSrc / 1000;
                    uintptr_t dstNodeId = pinDst / 1000;
                    std::string srcName = resolvePinQualifiedName(pinSrc, "col_A");
                    std::string dstName = resolvePinQualifiedName(pinDst, "col_B");

                    // Cherche si une jointure existe déjà entre ces deux mêmes tables
                    auto existingIt = std::find_if(
                        m_visualQueryLinks.begin(), m_visualQueryLinks.end(),
                        [srcNodeId, dstNodeId](const VisualQueryLink &l)
                        {
                            if (l.isSetOperation)
                                return false;
                            uintptr_t lSrc = l.startPinId / 1000;
                            uintptr_t lDst = l.endPinId / 1000;
                            return (lSrc == srcNodeId && lDst == dstNodeId) ||
                                   (lSrc == dstNodeId && lDst == srcNodeId);
                        });

                    if (existingIt != m_visualQueryLinks.end())
                    {
                        // Si le lien provient d'un ancien état sans vecteur conditions rempli, on l'initialise
                        if (existingIt->conditions.empty())
                        {
                            existingIt->conditions.push_back(JoinCondition{
                                existingIt->startPinId, existingIt->endPinId,
                                existingIt->leftFieldName, existingIt->rightFieldName,
                                existingIt->op});
                        }

                        // Aligne le sens du nouveau critère sur la table gauche/droite du JOIN existant
                        bool reversed = (existingIt->startPinId / 1000 != srcNodeId);
                        JoinCondition newCond{
                            reversed ? pinDst : pinSrc,
                            reversed ? pinSrc : pinDst,
                            reversed ? dstName : srcName,
                            reversed ? srcName : dstName,
                            cppsqlx::SQLOperator::Equal};

                        // Évite d'ajouter deux fois exactement le même critère
                        bool alreadyExists = std::any_of(
                            existingIt->conditions.begin(), existingIt->conditions.end(),
                            [&newCond](const JoinCondition &c)
                            {
                                return c.leftFieldName == newCond.leftFieldName &&
                                       c.rightFieldName == newCond.rightFieldName &&
                                       c.op == newCond.op;
                            });

                        if (!alreadyExists)
                        {
                            existingIt->conditions.push_back(std::move(newCond));
                            recordProjectHistoryAction(tr("history.connect_query_nodes"), std::move(historyBefore));
                        }
                    }
                    else
                    {
                        uintptr_t newId = m_visualQueryLinks.size() + 1;
                        VisualQueryLink newLink{
                            newId, pinSrc, pinDst, newId + 5000, newId + 10000, newId + 15000,
                            cppsqlx::JoinType::INNER, srcName, dstName, cppsqlx::SQLOperator::Equal};

                        newLink.conditions.push_back(JoinCondition{
                            pinSrc, pinDst, srcName, dstName, cppsqlx::SQLOperator::Equal});

                        ed::SetNodePosition(newLink.centralNodeId, ImVec2(0.0f, 0.0f));
                        m_visualQueryLinks.push_back(std::move(newLink));
                        recordProjectHistoryAction(tr("history.connect_query_nodes"), std::move(historyBefore));
                    }
                }
            }
        }
    }
    ed::EndCreate();

    if (ed::BeginDelete())
    {
        ed::NodeId deletedNodeId;
        while (ed::QueryDeletedNode(&deletedNodeId))
        {
            if (ed::AcceptDeletedItem())
            {
                auto historyBefore = captureProjectHistorySnapshot();
                uintptr_t removedId = deletedNodeId.Get();
                std::erase_if(m_visualQueryNodes, [removedId](const VisualQueryNode &node)
                              { return node.id == removedId; });
                std::erase_if(m_visualQueryPredicates, [removedId](const VisualQueryPredicate &pred)
                              { return pred.id == removedId; });
                std::erase_if(m_visualQueryLinks, [removedId](const VisualQueryLink &l)
                              { return (l.startPinId / 1000 == removedId) || (l.endPinId / 1000 == removedId) || (l.centralNodeId == removedId); });
                recordProjectHistoryAction(tr("history.delete_query_node"), std::move(historyBefore));
            }
        }
    }
    ed::EndDelete();
}

void Application::propagateNodeAliasChange(uintptr_t nodeId, const std::string &oldAlias, const std::string &newAlias)
{
    if (oldAlias.empty() || newAlias.empty() || oldAlias == newAlias)
        return;

    std::string oldPrefix = oldAlias + ".";
    std::string newPrefix = newAlias + ".";

    for (auto &item : m_projectionItems)
    {
        if (!item.isCustomExpression && item.sourceNodeId == nodeId)
        {
            if (item.sqlExpression.starts_with(oldPrefix))
                item.sqlExpression.replace(0, oldPrefix.length(), newPrefix);
        }
        else if (item.isCustomExpression)
        {
            replaceSqlQualifier(item.sqlExpression, oldAlias, newAlias);
        }
    }

    for (auto &pred : m_visualQueryPredicates)
    {
        if (pred.isCustomExpression)
            replaceSqlQualifier(pred.customSqlCondition, oldAlias, newAlias);
    }
}

void Application::renderSingleDatasetNode(VisualQueryNode &visualNode)
{
    if (visualNode.needsPositionInitialization)
    {
        visualNode.needsPositionInitialization = false;
        ed::SetNodePosition(visualNode.id, visualNode.position);
    }

    if (visualNode.isCTE)
        ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.95f, 0.70f, 0.25f, 0.90f));

    ed::BeginNode(visualNode.id);
    ImGui::BeginGroup();

    if (visualNode.isCTE)
    {
        dizui::icons::drawIconLabel(ICON_LC_FILE_TEXT, ("CTE: " + visualNode.datasetName).c_str(), ImVec4(0.95f, 0.70f, 0.25f, 1.0f));
        ImGui::SameLine(250.0f);
        ImGui::PushID(("preview_cte_" + std::to_string(visualNode.id)).c_str());
        if (dizui::icons::smallButton(ICON_LC_EYE, ("###PreviewCte" + std::to_string(visualNode.id)).c_str()))
            m_pendingCtePreviewName = visualNode.datasetName;
        ImGui::SetItemTooltip("%s '%s'", tr("node.preview_cte_tooltip"), visualNode.datasetName.c_str());
        ImGui::PopID();
    }
    else
    {
        dizui::icons::drawIconLabel(ICON_LC_DATABASE,
                                    (std::string(tr("node.table_prefix")) + ": " + visualNode.datasetName).c_str(),
                                    ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
    }

    ImGui::TextDisabled("  %s :", tr("node.alias_label"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110.0f);

    std::array<char, 256> aliasBuf{};
    std::snprintf(aliasBuf.data(), aliasBuf.size(), "%s", visualNode.alias.c_str());
    if (ImGui::InputText(("##alias_" + std::to_string(visualNode.id)).c_str(), aliasBuf.data(), aliasBuf.size()))
    {
        std::string oldAlias = visualNode.alias;
        std::string newAlias = aliasBuf.data();
        visualNode.alias = newAlias;
        propagateNodeAliasChange(visualNode.id, oldAlias, newAlias);
    }

    ImGui::Spacing();
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    auto drawColumnRow = [&](size_t index, const std::string &rawColName, const std::string &rawColType)
    {
        std::string fieldName = (rawColName.length() > 14) ? (rawColName.substr(0, 11) + "...") : rawColName;
        uintptr_t inputPinId = (visualNode.id * 1000) + index;

        ed::BeginPin(inputPinId, ed::PinKind::Input);
        ImGui::PushID(static_cast<int>(inputPinId));
        bool isSelected = visualNode.selectedColumns.contains(index);
        if (ImGui::Checkbox("##select_col", &isSelected))
        {
            std::string qualExpr = visualNode.alias.empty() ? rawColName : (visualNode.alias + "." + rawColName);
            std::string defaultAlias = visualNode.alias.empty() ? rawColName : (visualNode.alias + "_" + rawColName);

            if (isSelected)
            {
                visualNode.selectedColumns.insert(index);
                auto it = std::find_if(m_projectionItems.begin(), m_projectionItems.end(),
                                       [&qualExpr](const VisualProjectionItem &item)
                                       { return !item.isCustomExpression && item.sqlExpression == qualExpr; });
                if (it == m_projectionItems.end())
                {
                    uintptr_t nextId = m_projectionItems.size() + 70000;
                    m_projectionItems.push_back(VisualProjectionItem{
                        nextId, defaultAlias, qualExpr, false, false, visualNode.id});
                }

                if (!m_hasProjectionNode)
                {
                    m_hasProjectionNode = true;
                    m_needsProjectionPosInit = true;
                }
            }
            else
            {
                visualNode.selectedColumns.erase(index);
                std::erase_if(m_projectionItems, [&qualExpr](const VisualProjectionItem &item)
                              { return !item.isCustomExpression && item.sqlExpression == qualExpr; });
            }
        }
        ImGui::PopID();

        ImGui::SameLine();
        ImGui::TextDisabled("%s", fieldName.c_str());
        ed::EndPin();

        ImGui::SameLine(140.0f);
        std::string fieldType = (rawColType.length() > 16) ? (rawColType.substr(0, 13) + "...") : rawColType;
        ImGui::TextColored(ImVec4(0.4f, 0.75f, 0.4f, 0.75f), ":  %s", fieldType.c_str());

        ImGui::SameLine(280.0f);
        uintptr_t outputPinId = inputPinId + 500;
        ed::BeginPin(outputPinId, ed::PinKind::Output);
        ImGui::TextColored(dizui::icons::Niagara, "%s", ICON_LC_CHEVRON_RIGHT);
        ed::EndPin();
    };

    if (visualNode.isCTE)
    {
        if (const SavedQuery *foundQuery = findSavedQuery(visualNode.datasetName))
        {
            if (foundQuery->outputSchema.empty())
            {
                ImGui::TextDisabled("  %s", tr("node.empty_cte_schema"));
            }
            else
            {
                for (size_t idx = 0; idx < foundQuery->outputSchema.size(); ++idx)
                    drawColumnRow(idx, foundQuery->outputSchema[idx].name, foundQuery->outputSchema[idx].dataType);
            }
        }
        else
        {
            ImGui::TextColored(ImVec4(0.95f, 0.35f, 0.35f, 1.0f), "  %s", tr("node.query_not_found"));
        }
    }
    else if (m_activeProject && m_activeProject->datasets().contains(visualNode.datasetName))
    {
        const auto &dataset = m_activeProject->datasets().at(visualNode.datasetName);
        for (const auto &[index, colObj] : dataset.columns())
            drawColumnRow(index, colObj.name(), colObj.type());
    }

    ImGui::Spacing();
    ImGui::EndGroup();
    ed::EndNode();

    if (visualNode.isCTE)
        ed::PopStyleColor();
}

void Application::renderCanvasDatasetNodes()
{
    for (auto &visualNode : m_visualQueryNodes)
        renderSingleDatasetNode(visualNode);
}

void Application::mergeLegacyPredicatesIfNeeded()
{
    if (m_visualQueryPredicates.size() <= 1)
        return;

    std::string combinedSql;
    for (const auto &p : m_visualQueryPredicates)
    {
        std::string part = p.isCustomExpression
                               ? p.customSqlCondition
                               : (p.targetColumn + " " + std::string(cppsqlx::toSQL(p.op)) + " " + p.value);
        if (!part.empty())
        {
            if (!combinedSql.empty())
                combinedSql += " AND ";
            combinedSql += part;
        }
    }
    auto &primary = m_visualQueryPredicates.front();
    primary.isCustomExpression = true;
    primary.customSqlCondition = combinedSql;
    m_visualQueryPredicates.resize(1);
}

void Application::renderCanvasFilterNodes()
{
    if (m_visualQueryPredicates.empty())
        return;

    mergeLegacyPredicatesIfNeeded();
    auto &predicateNode = m_visualQueryPredicates.front();

    if (predicateNode.needsPositionInitialization)
    {
        predicateNode.needsPositionInitialization = false;
        ed::SetNodePosition(predicateNode.id, predicateNode.position);
    }

    ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0.22f, 0.15f, 0.32f, 0.85f));
    ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.55f, 0.35f, 0.9f, 1.0f));

    ed::BeginNode(predicateNode.id);
    ImGui::BeginGroup();

    dizui::icons::drawIconLabel(ICON_LC_FILTER, tr("filter.node_title"), ImVec4(0.75f, 0.55f, 1.0f, 1.0f));
    ImGui::Spacing();
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    ed::BeginPin(predicateNode.inputPinId, ed::PinKind::Input);
    ImGui::TextDisabled(" ▪ %s", tr("filter.pin_in"));
    ed::EndPin();
    ImGui::SameLine();

    std::string liveTargetColumn = predicateNode.targetColumn;
    if (predicateNode.connectedSrcPinId != 0)
    {
        uintptr_t tableNodeId = predicateNode.connectedSrcPinId / 1000;
        for (const auto &n : m_visualQueryNodes)
        {
            if (n.id == tableNodeId)
                liveTargetColumn = n.alias + "." + stripColumnQualifier(predicateNode.targetColumn);
        }
    }

    std::string summary;
    if (predicateNode.isCustomExpression)
    {
        summary = predicateNode.customSqlCondition.empty() ? tr("filter.define_expr_placeholder") : predicateNode.customSqlCondition;
    }
    else
    {
        std::string opSymbol = std::string(cppsqlx::toSQL(predicateNode.op));
        const std::string value = predicateNode.useParameter
                                      ? ":" + predicateNode.parameterName
                                      : (predicateNode.value.empty() ? "?" : predicateNode.value);
        summary = liveTargetColumn + " " + opSymbol + " " + value;
    }

    if (summary.length() > 34)
        summary = summary.substr(0, 31) + "...";

    std::string summaryBtnLabel = summary + "###FilterSummaryBtn_" + std::to_string(predicateNode.id);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.55f, 0.35f, 0.9f, 0.25f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.55f, 0.35f, 0.9f, 0.45f));
    if (ImGui::Button(summaryBtnLabel.c_str(), ImVec2(170.0f, 24.0f)))
    {
        m_editingPredicate = &predicateNode;
        m_showPredicateModal = true;
    }
    ImGui::PopStyleColor(2);
    ImGui::SetItemTooltip("%s", tr("filter.edit_tooltip"));
    ImGui::SameLine();

    ed::BeginPin(predicateNode.outputPinId, ed::PinKind::Output);
    dizui::icons::drawGlyph(ICON_LC_CHEVRON_RIGHT);
    ed::EndPin();

    ImGui::EndGroup();
    ed::EndNode();
    ed::PopStyleColor(2);

    if (predicateNode.connectedSrcPinId != 0)
    {
        ed::Link(predicateNode.id + 90000, predicateNode.connectedSrcPinId, predicateNode.inputPinId, ImVec4(1.0f, 1.0f, 1.0f, 1.0f), 2.5f);
    }
}

void Application::renderCanvasJoinNodes()
{
    for (auto &link : m_visualQueryLinks)
    {
        ImGui::PushID(static_cast<int>(link.id));

        if (link.startPinId >= 500000)
        {
            ed::Link(link.id * 10, link.startPinId, link.endPinId, ImVec4(1.0f, 1.0f, 1.0f, 0.8f), 2.0f);
            ImGui::PopID();
            continue;
        }

        uintptr_t srcNodeId = link.startPinId / 1000;
        uintptr_t dstNodeId = link.endPinId / 1000;
        ImVec2 pStart = ed::GetNodePosition(srcNodeId);

        if (link.needsJoinPosInit)
        {
            link.needsJoinPosInit = false;
            ed::SetNodePosition(link.centralNodeId, link.joinPosition);
        }
        else
        {
            ImVec2 currentPos = ed::GetNodePosition(link.centralNodeId);
            if (currentPos.x == 0.0f && currentPos.y == 0.0f)
            {
                uintptr_t srcColIdx = link.startPinId % 1000;
                if (srcColIdx >= 500)
                    srcColIdx -= 500;
                float srcPinY = pStart.y + 53.0f + (static_cast<float>(srcColIdx) * 23.5f) + 11.0f;
                ed::SetNodePosition(link.centralNodeId, ImVec2(pStart.x + 302.0f + 45.0f, srcPinY - 20.0f));
            }
        }

        ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0.12f, 0.28f, 0.18f, 0.85f));
        ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.25f, 0.75f, 0.45f, 1.0f));

        ed::BeginNode(link.centralNodeId);
        ImVec2 localCursor = ImGui::GetCursorPos();
        ImGui::BeginGroup();

        std::string joinLabel = "INNER JOIN";
        ImVec4 iconColor(0.25f, 0.75f, 0.45f, 1.0f);

        if (link.isSetOperation)
        {
            joinLabel = cppsqlx::toString(link.setOp);
            iconColor = ImVec4(0.75f, 0.45f, 0.95f, 1.0f);
        }
        else if (link.type == cppsqlx::JoinType::LEFT)
        {
            joinLabel = "LEFT JOIN";
            iconColor = ImVec4(0.40f, 0.80f, 0.40f, 1.0f);
        }
        else if (link.type == cppsqlx::JoinType::RIGHT)
        {
            joinLabel = "RIGHT JOIN";
            iconColor = ImVec4(0.85f, 0.65f, 0.20f, 1.0f);
        }
        else if (link.type == cppsqlx::JoinType::FULL)
        {
            joinLabel = "FULL JOIN";
            iconColor = ImVec4(0.90f, 0.40f, 0.90f, 1.0f);
        }

        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(iconColor.x, iconColor.y, iconColor.z, 0.20f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(iconColor.x, iconColor.y, iconColor.z, 0.40f));
        if (ImGui::Button(joinLabel.c_str(), ImVec2(140.0f, 24.0f)))
        {
            m_editingJoinLink = &link;
            m_showJoinModal = true;
        }
        ImGui::PopStyleColor(2);
        ImGui::Spacing();

        std::string srcAlias;
        std::string dstAlias;
        for (const auto &n : m_visualQueryNodes)
        {
            if (n.id == srcNodeId)
                srcAlias = n.alias;
            if (n.id == dstNodeId)
                dstAlias = n.alias;
        }

        std::string displayExpr;
        if (link.isSetOperation)
        {
            displayExpr = srcAlias + " " + joinLabel + " " + dstAlias;
        }
        else if (link.conditions.empty())
        {
            std::string leftPure = stripColumnQualifier(link.leftFieldName);
            std::string rightPure = stripColumnQualifier(link.rightFieldName);
            std::string opSymbol = std::string(cppsqlx::toSQL(link.op));
            displayExpr = srcAlias + "." + leftPure + " " + opSymbol + " " + dstAlias + "." + rightPure;
        }
        else
        {
            for (size_t i = 0; i < link.conditions.size(); ++i)
            {
                if (i > 0)
                    displayExpr += "\nAND ";

                const auto &cond = link.conditions[i];
                std::string leftPure = stripColumnQualifier(cond.leftFieldName);
                std::string rightPure = stripColumnQualifier(cond.rightFieldName);
                std::string opSymbol = std::string(cppsqlx::toSQL(cond.op));
                displayExpr += srcAlias + "." + leftPure + " " + opSymbol + " " + dstAlias + "." + rightPure;
            }
        }

        if (displayExpr.length() > 24)
            displayExpr = displayExpr.substr(0, 21) + "...";

        float textWidth = ImGui::CalcTextSize(displayExpr.c_str()).x;
        if (textWidth < 140.0f)
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (140.0f - textWidth) * 0.5f);
        ImGui::TextDisabled("%s", displayExpr.c_str());
        ImGui::EndGroup();

        // Superposition logique des Pins pour l'effet de câble continu traversant
        ImGui::SetCursorPos(ImVec2(localCursor.x + 70.0f, localCursor.y + 12.0f));
        ed::BeginPin(link.leftPinId, ed::PinKind::Input);
        ed::EndPin();
        ImGui::SameLine(0.0f, 0.0f);
        ed::BeginPin(link.rightPinId, ed::PinKind::Output);
        ed::EndPin();

        ed::EndNode();
        ed::PopStyleColor(2);

        ed::Link(link.id * 10, link.startPinId, link.leftPinId, ImVec4(0.7f, 0.7f, 0.7f, 0.6f), 2.0f);
        ed::Link(link.id * 10 + 1, link.rightPinId, link.endPinId, iconColor, 2.5f);
        ImGui::PopID();
    }
}

void Application::renderCanvasProjectionNode()
{
    if (!m_hasProjectionNode && m_projectionItems.empty())
        return;

    const uintptr_t PROJECTION_NODE_ID = 99000;
    if (m_needsProjectionPosInit)
    {
        m_needsProjectionPosInit = false;
        ed::SetNodePosition(PROJECTION_NODE_ID, m_projectionNodePos);
    }

    ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0.14f, 0.20f, 0.28f, 0.92f));
    ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.25f, 0.70f, 0.95f, 1.0f));
    ed::PushStyleVar(ed::StyleVar_NodePadding, ImVec4(10.0f, 10.0f, 10.0f, 10.0f));
    ed::PushStyleVar(ed::StyleVar_NodeRounding, 6.0f);

    ed::BeginNode(PROJECTION_NODE_ID);
    ImGui::BeginGroup();

    dizui::icons::drawIconLabel(ICON_LC_LAYERS, tr("projection.node_title"), ImVec4(0.35f, 0.80f, 1.0f, 1.0f));
    ImGui::SameLine(250.0f);
    if (dizui::icons::smallButton(ICON_LC_PLUS_CIRCLE, "###AddProjExprBtn"))
    {
        m_editingProjectionIndex = -1;
        std::memset(m_exprAliasBuf, 0, sizeof(m_exprAliasBuf));
        std::memset(m_exprFormulaBuf, 0, sizeof(m_exprFormulaBuf));
        m_exprIsAggregate = false;
        m_exprIsWindow = false;
        m_showExpressionModal = true;
    }
    ImGui::SetItemTooltip("%s", tr("projection.add_expr_tooltip"));

    ImGui::Dummy(ImVec2(0.0f, 6.0f));
    ImGui::Spacing();

    if (m_projectionItems.empty())
    {
        ImGui::TextDisabled("%s", tr("projection.empty_hint"));
    }
    else
    {
        int indexToDelete = -1;
        int indexMoveUp = -1;
        int indexMoveDown = -1;

        for (int i = 0; i < static_cast<int>(m_projectionItems.size()); ++i)
        {
            auto &item = m_projectionItems[i];
            ImGui::PushID(static_cast<int>(item.id) + i);

            if (item.isWindowFunction)
                ImGui::TextColored(ImVec4(0.75f, 0.55f, 1.0f, 1.0f), "[win]");
            else if (item.isCustomExpression)
                ImGui::TextColored(ImVec4(0.95f, 0.75f, 0.25f, 1.0f), "[fx]");
            else
                ImGui::TextDisabled("[col]");

            ImGui::SameLine();

            std::string displayLabel = item.alias + " = " + item.sqlExpression;
            if (displayLabel.length() > 34)
                displayLabel = displayLabel.substr(0, 31) + "...";

            std::string selectableLabel = displayLabel + "###ProjItemSelect";
            if (ImGui::Selectable(selectableLabel.c_str(), false, ImGuiSelectableFlags_None, ImVec2(210.0f, 18.0f)))
            {
                m_editingProjectionIndex = i;
                copyStringToBuffer(m_exprAliasBuf, item.alias);
                copyStringToBuffer(m_exprFormulaBuf, item.sqlExpression);
                m_exprIsAggregate = item.isAggregate;
                m_exprIsWindow = item.isWindowFunction;
                m_showExpressionModal = true;
            }
            ImGui::SetItemTooltip("%s :\n%s AS %s", tr("projection.edit_item_tooltip"), item.sqlExpression.c_str(), item.alias.c_str());

            ImGui::SameLine();
            if (i > 0 && ImGui::SmallButton("^"))
                indexMoveUp = i;
            ImGui::SameLine();
            if (i + 1 < static_cast<int>(m_projectionItems.size()) && ImGui::SmallButton("v"))
                indexMoveDown = i;
            ImGui::SameLine();
            if (ImGui::SmallButton("x"))
                indexToDelete = i;

            ImGui::PopID();
        }

        std::optional<ProjectHistorySnapshot> historyBefore;
        if (indexMoveUp > 0 || indexMoveDown >= 0 || indexToDelete >= 0)
            historyBefore = captureProjectHistorySnapshot();

        if (indexMoveUp > 0)
            std::swap(m_projectionItems[indexMoveUp], m_projectionItems[indexMoveUp - 1]);
        if (indexMoveDown >= 0)
            std::swap(m_projectionItems[indexMoveDown], m_projectionItems[indexMoveDown + 1]);
        if (indexToDelete >= 0)
            m_projectionItems.erase(m_projectionItems.begin() + indexToDelete);
        if (historyBefore)
            recordProjectHistoryAction(tr("history.edit_projection"), std::move(*historyBefore));
    }

    ImGui::EndGroup();
    ed::EndNode();

    ed::PopStyleVar(2);
    ed::PopStyleColor(2);
}

void Application::renderGraphFieldsPalette(const std::function<void(const std::string &)> &onSelectField, bool showTooltips)
{
    if (m_visualQueryNodes.empty())
    {
        ImGui::TextDisabled("%s", tr("expr_modal.empty_canvas_hint"));
        return;
    }

    for (const auto &node : m_visualQueryNodes)
    {
        std::string prefix = node.alias.empty() ? "" : (node.alias + ".");
        std::string header = (node.isCTE ? "[CTE] " : "") + node.alias + " (" + node.datasetName + ")";

        if (node.isCTE)
        {
            if (dizui::icons::treeNodeEx(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
            {
                if (const SavedQuery *sq = findSavedQuery(node.datasetName))
                {
                    for (const auto &col : sq->outputSchema)
                    {
                        std::string qual = prefix + col.name;
                        if (ImGui::Selectable(qual.c_str()))
                            onSelectField(qual);
                        if (showTooltips)
                            ImGui::SetItemTooltip("%s '%s' (%s)", tr("expr_modal.insert_col_tooltip"), qual.c_str(), col.dataType.c_str());
                    }
                }
                else
                {
                    ImGui::TextDisabled("%s", tr("expr_modal.cte_schema_not_found"));
                }
                ImGui::TreePop();
            }
        }
        else if (m_activeProject && m_activeProject->datasets().contains(node.datasetName))
        {
            const auto &ds = m_activeProject->datasets().at(node.datasetName);
            if (dizui::icons::treeNodeEx(header.c_str(), ImGuiTreeNodeFlags_DefaultOpen))
            {
                for (const auto &[idx, col] : ds.columns())
                {
                    (void)idx;
                    std::string qual = prefix + col.name();
                    if (ImGui::Selectable(qual.c_str()))
                        onSelectField(qual);
                    if (showTooltips)
                        ImGui::SetItemTooltip("%s '%s' (%s)", tr("expr_modal.insert_col_tooltip"), qual.c_str(), col.type().c_str());
                }
                ImGui::TreePop();
            }
        }
    }
}

void Application::renderQueryModals()
{
    renderJoinModal();
    renderPredicateModal();
    renderExpressionEditorModal();
}

void Application::renderJoinModal()
{
    std::string joinModalTitle = std::string(tr("join_modal.title")) + "###JoinClauseModal";
    if (m_showJoinModal && m_editingJoinLink != nullptr)
        ImGui::OpenPopup(joinModalTitle.c_str());

    if (!ImGui::BeginPopupModal(joinModalTitle.c_str(), &m_showJoinModal, ImGuiWindowFlags_None))
        return;

    uintptr_t srcNodeId = m_editingJoinLink->startPinId / 1000;
    uintptr_t dstNodeId = m_editingJoinLink->endPinId / 1000;
    std::string currentSrcAlias;
    std::string currentDstAlias;

    for (const auto &n : m_visualQueryNodes)
    {
        if (n.id == srcNodeId)
            currentSrcAlias = n.alias;
        if (n.id == dstNodeId)
            currentDstAlias = n.alias;
    }

    if (m_editingJoinLink->isSetOperation)
        dizui::icons::drawIconLabel(ICON_LC_SETTINGS, tr("join_modal.union_subtitle"), ImVec4(0.75f, 0.45f, 0.95f, 1.0f));
    else
        dizui::icons::drawIconLabel(ICON_LC_SETTINGS, tr("join_modal.join_subtitle"), ImVec4(0.3f, 0.75f, 1.0f, 1.0f));

    ImGui::Separator();
    ImGui::Spacing();

    std::string setOpCheckLabel = std::string(tr("join_modal.enable_set_op")) + "###JoinSetOpCheck";
    ImGui::Checkbox(setOpCheckLabel.c_str(), &m_editingJoinLink->isSetOperation);
    ImGui::Separator();
    ImGui::Spacing();

    if (m_editingJoinLink->isSetOperation)
    {
        ImGui::TextDisabled("%s", tr("join_modal.set_op_section"));
        ImGui::Spacing();

        int currentSetOp = static_cast<int>(m_editingJoinLink->setOp);
        ImGui::RadioButton(tr("join_modal.union_all_desc"), &currentSetOp, static_cast<int>(cppsqlx::SetOperator::UNION_ALL));
        ImGui::RadioButton(tr("join_modal.union_desc"), &currentSetOp, static_cast<int>(cppsqlx::SetOperator::UNION));
        ImGui::RadioButton(tr("join_modal.intersect_desc"), &currentSetOp, static_cast<int>(cppsqlx::SetOperator::INTERSECT));
        ImGui::RadioButton(tr("join_modal.except_desc"), &currentSetOp, static_cast<int>(cppsqlx::SetOperator::EXCEPT));
        m_editingJoinLink->setOp = static_cast<cppsqlx::SetOperator>(currentSetOp);

        ImGui::Spacing();
        ImGui::TextDisabled("%s : %s  %s  %s",
                            tr("join_modal.assembled_flow"),
                            currentSrcAlias.c_str(),
                            cppsqlx::toString(m_editingJoinLink->setOp).c_str(),
                            currentDstAlias.c_str());
        ImGui::TextDisabled("%s", tr("join_modal.same_columns_hint"));
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        float availX = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + availX - 120.0f);
        if (ImGui::Button(tr("btn.save"), ImVec2(120, 0)))
        {
            m_showJoinModal = false;
            ImGui::CloseCurrentPopup();
        }
    }
    else
    {
        // Garantit qu'il y a toujours au moins 1 condition dans le vecteur
        if (m_editingJoinLink->conditions.empty())
        {
            m_editingJoinLink->conditions.push_back(JoinCondition{
                m_editingJoinLink->startPinId,
                m_editingJoinLink->endPinId,
                m_editingJoinLink->leftFieldName,
                m_editingJoinLink->rightFieldName,
                m_editingJoinLink->op});
        }

        ImGui::TextDisabled("%s", tr("join_modal.join_type_section"));
        int currentType = static_cast<int>(m_editingJoinLink->type);
        ImGui::RadioButton(tr("join_modal.inner_desc"), &currentType, static_cast<int>(cppsqlx::JoinType::INNER));
        ImGui::RadioButton(tr("join_modal.left_desc"), &currentType, static_cast<int>(cppsqlx::JoinType::LEFT));
        ImGui::RadioButton(tr("join_modal.right_desc"), &currentType, static_cast<int>(cppsqlx::JoinType::RIGHT));
        ImGui::RadioButton(tr("join_modal.full_desc"), &currentType, static_cast<int>(cppsqlx::JoinType::FULL));
        m_editingJoinLink->type = static_cast<cppsqlx::JoinType>(currentType);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextDisabled("%s", tr("join_modal.condition_section"));
        ImGui::Spacing();

        int conditionToRemove = -1;
        bool hasMultipleConditions = (m_editingJoinLink->conditions.size() > 1);
        int colCount = hasMultipleConditions ? 4 : 3;

        if (ImGui::BeginTable("##join_expr_table", colCount, ImGuiTableFlags_Resizable))
        {
            ImGui::TableSetupColumn(tr("join_modal.col_left"), ImGuiTableColumnFlags_WidthStretch, 0.41f);
            ImGui::TableSetupColumn(tr("join_modal.col_op"), ImGuiTableColumnFlags_WidthStretch, 0.14f);
            ImGui::TableSetupColumn(tr("join_modal.col_right"), ImGuiTableColumnFlags_WidthStretch, 0.41f);
            if (hasMultipleConditions)
                ImGui::TableSetupColumn("##col_del", ImGuiTableColumnFlags_WidthFixed, 28.0f);

            ImGui::TableHeadersRow();

            for (size_t i = 0; i < m_editingJoinLink->conditions.size(); ++i)
            {
                auto &cond = m_editingJoinLink->conditions[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();

                std::string liveLeftDisplay = currentSrcAlias + "." + stripColumnQualifier(cond.leftFieldName);
                std::string liveRightDisplay = currentDstAlias + "." + stripColumnQualifier(cond.rightFieldName);

                ImGui::TableSetColumnIndex(0);
                if (i > 0)
                {
                    ImGui::TextDisabled("AND");
                    ImGui::SameLine();
                }
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::BeginCombo("##left_field_combo", liveLeftDisplay.c_str()))
                {
                    ImGui::Selectable(liveLeftDisplay.c_str(), true);
                    ImGui::EndCombo();
                }

                ImGui::TableSetColumnIndex(1);
                ImGui::SetNextItemWidth(-1.0f);
                std::string_view currentOpSymbol = cppsqlx::toSQL(cond.op);
                if (ImGui::BeginCombo("##op_combo", currentOpSymbol.data()))
                {
                    for (const auto &item : cppsqlx::operatorMap)
                    {
                        if (cppsqlx::isLogical(item.op))
                            continue;
                        if (ImGui::Selectable(item.symbol.data(), cond.op == item.op))
                            cond.op = item.op;
                    }
                    ImGui::EndCombo();
                }

                ImGui::TableSetColumnIndex(2);
                ImGui::SetNextItemWidth(-1.0f);
                if (ImGui::BeginCombo("##right_field_combo", liveRightDisplay.c_str()))
                {
                    ImGui::Selectable(liveRightDisplay.c_str(), true);
                    ImGui::EndCombo();
                }

                if (hasMultipleConditions)
                {
                    ImGui::TableSetColumnIndex(3);
                    if (ImGui::SmallButton("X"))
                        conditionToRemove = static_cast<int>(i);
                }

                ImGui::PopID();
            }

            ImGui::EndTable();
        }

        if (conditionToRemove >= 0)
        {
            m_editingJoinLink->conditions.erase(m_editingJoinLink->conditions.begin() + conditionToRemove);
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        float availX = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + availX - 120.0f);
        if (ImGui::Button(tr("btn.save"), ImVec2(120, 0)))
        {
            for (auto &cond : m_editingJoinLink->conditions)
            {
                cond.leftFieldName = currentSrcAlias + "." + stripColumnQualifier(cond.leftFieldName);
                cond.rightFieldName = currentDstAlias + "." + stripColumnQualifier(cond.rightFieldName);
            }

            // Synchronise les champs principaux avec le premier critère pour la rétrocompatibilité
            if (!m_editingJoinLink->conditions.empty())
            {
                const auto &first = m_editingJoinLink->conditions.front();
                m_editingJoinLink->startPinId = first.startPinId;
                m_editingJoinLink->endPinId = first.endPinId;
                m_editingJoinLink->leftFieldName = first.leftFieldName;
                m_editingJoinLink->rightFieldName = first.rightFieldName;
                m_editingJoinLink->op = first.op;
            }

            m_showJoinModal = false;
            ImGui::CloseCurrentPopup();
        }
    }

    ImGui::EndPopup();
}

void Application::renderSimplePredicateEditor(const std::string &modalTargetDisplay)
{
    ImGui::TextDisabled("%s", tr("where_modal.target_field_label"));
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(1.0f, 1.0f, 1.0f, 1.0f), "%s", modalTargetDisplay.c_str());
    ImGui::Spacing();
    ImGui::TextDisabled("%s", tr("where_modal.edit_expr_header"));
    ImGui::Spacing();

    if (!ImGui::BeginTable("##predicate_expr_table", 2, ImGuiTableFlags_Resizable))
        return;

    ImGui::TableSetupColumn(tr("where_modal.col_operator"), ImGuiTableColumnFlags_WidthStretch, 0.35f);
    ImGui::TableSetupColumn(tr("where_modal.col_value"), ImGuiTableColumnFlags_WidthStretch, 0.65f);
    ImGui::TableHeadersRow();
    ImGui::TableNextRow();

    ImGui::TableSetColumnIndex(0);
    ImGui::SetNextItemWidth(-1.0f);
    std::string_view currentOpSymbol = cppsqlx::toSQL(m_editingPredicate->op);
    if (ImGui::BeginCombo("##pred_op_combo", currentOpSymbol.data()))
    {
        for (const auto &item : cppsqlx::operatorMap)
        {
            if (cppsqlx::isLogical(item.op))
                continue;
            if (ImGui::Selectable(item.symbol.data(), m_editingPredicate->op == item.op))
                m_editingPredicate->op = item.op;
        }
        ImGui::EndCombo();
    }

    ImGui::TableSetColumnIndex(1);
    ImGui::SetNextItemWidth(-1.0f);
    char valBuf[256];
    copyStringToBuffer(valBuf, m_editingPredicate->value);
    if (m_editingPredicate->useParameter)
        ImGui::BeginDisabled();
    if (ImGui::InputText("##pred_value_input", valBuf, sizeof(valBuf)))
        m_editingPredicate->value = valBuf;
    if (m_editingPredicate->useParameter)
        ImGui::EndDisabled();

    ImGui::EndTable();

    ImGui::Spacing();
    ImGui::Checkbox(tr("where_modal.use_parameter"), &m_editingPredicate->useParameter);
    if (m_editingPredicate->useParameter)
    {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(220.0f);
        char parameterName[128];
        copyStringToBuffer(parameterName, m_editingPredicate->parameterName);
        if (ImGui::InputText(tr("where_modal.parameter_name"), parameterName, sizeof(parameterName)))
            m_editingPredicate->parameterName = parameterName;
        if (m_editingPredicate->parameterName.empty())
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.3f, 1.0f), "%s", tr("where_modal.parameter_required"));
    }
}

void Application::renderAdvancedPredicateEditor()
{
    static FormulaCursorState s_whereCursorState{};

    if (std::strlen(m_whereExprFormulaBuf) == 0 && !m_editingPredicate->customSqlCondition.empty())
    {
        copyStringToBuffer(m_whereExprFormulaBuf, m_editingPredicate->customSqlCondition);
        s_whereCursorState.cursorPos = static_cast<int>(std::strlen(m_whereExprFormulaBuf));
        s_whereCursorState.pendingCursorPos = -1;
    }

    int currentBufLen = static_cast<int>(std::strlen(m_whereExprFormulaBuf));
    s_whereCursorState.cursorPos = std::clamp(s_whereCursorState.cursorPos, 0, currentBufLen);

    float bodyHeight = ImGui::GetContentRegionAvail().y - 45.0f;
    if (bodyHeight < 180.0f)
        bodyHeight = 180.0f;

    auto onInsert = [&](const std::string &snippet)
    {
        insertSqlSnippet(m_whereExprFormulaBuf, s_whereCursorState, snippet);
    };

    // Colonne gauche : Champs du graphe (Tables ET CTE)
    ImGui::BeginChild("WhereFieldsPalette", ImVec2(220.0f, bodyHeight), true);
    ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.0f, 1.0f), "%s", tr("where_modal.graph_fields_header"));
    ImGui::Separator();
    renderGraphFieldsPalette(onInsert, false);
    ImGui::EndChild();

    ImGui::SameLine();

    // Colonne centrale : Zone de saisie de la condition SQL
    float centerWidth = ImGui::GetContentRegionAvail().x - 225.0f;
    ImGui::BeginChild("WhereFormulaZone", ImVec2(centerWidth, bodyHeight), true);
    ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.45f, 1.0f), "%s", tr("where_modal.sql_condition_header"));
    ImGui::TextDisabled("%s", tr("where_modal.named_parameter_hint"));
    ImGui::Separator();

    if (s_whereCursorState.needsRefocus)
    {
        ImGui::SetKeyboardFocusHere();
        s_whereCursorState.needsRefocus = false;
    }

    ImGui::InputTextMultiline(
        "##WhereCustomMultiline",
        m_whereExprFormulaBuf,
        IM_ARRAYSIZE(m_whereExprFormulaBuf),
        ImVec2(-1.0f, bodyHeight - 35.0f),
        ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackAlways,
        formulaCursorCallback,
        &s_whereCursorState);

    ImGui::EndChild();

    ImGui::SameLine();

    // Colonne droite : Opérateurs et fonctions SQL
    ImGui::BeginChild("WhereOperatorsPalette", ImVec2(220.0f, bodyHeight), true);
    ImGui::TextColored(ImVec4(0.75f, 0.55f, 1.0f, 1.0f), "%s", tr("where_modal.operators_header"));
    ImGui::Separator();

    static constexpr std::array<const char *, 21> whereSnippets = {
        " AND ", " OR ", " NOT ",
        " = ", " <> ", " > ", " < ", " >= ", " <= ",
        " LIKE '%'", " ILIKE '%'",
        " IN (, )", " NOT IN (, )",
        " BETWEEN  AND ",
        " IS NULL", " IS NOT NULL",
        "UPPER()", "LOWER()", "TRIM()",
        "COALESCE(, 0)", "EXTRACT(YEAR FROM )"};

    for (const char *snip : whereSnippets)
    {
        if (ImGui::Selectable(snip))
            onInsert(snip);
    }
    ImGui::EndChild();
}

void Application::renderPredicateModal()
{
    std::string whereModalTitle = std::string(tr("where_modal.title")) + "###WhereFilterModal";
    if (m_showPredicateModal && m_editingPredicate != nullptr)
        ImGui::OpenPopup(whereModalTitle.c_str());

    if (m_editingPredicate != nullptr && m_editingPredicate->isCustomExpression)
        ImGui::SetNextWindowSize(ImVec2(860.0f, 440.0f), ImGuiCond_Appearing);
    else
        ImGui::SetNextWindowSize(ImVec2(540.0f, 290.0f), ImGuiCond_Appearing);

    if (!ImGui::BeginPopupModal(whereModalTitle.c_str(), &m_showPredicateModal, ImGuiWindowFlags_None))
        return;

    dizui::icons::drawIconLabel(ICON_LC_FILTER, tr("where_modal.subtitle"), ImVec4(0.75f, 0.55f, 1.0f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    std::string modalTargetDisplay = m_editingPredicate->targetColumn;
    if (m_editingPredicate->connectedSrcPinId != 0)
    {
        uintptr_t tableNodeId = m_editingPredicate->connectedSrcPinId / 1000;
        for (const auto &n : m_visualQueryNodes)
        {
            if (n.id == tableNodeId)
                modalTargetDisplay = n.alias + "." + stripColumnQualifier(m_editingPredicate->targetColumn);
        }
    }

    std::string advExprCheckLabel = std::string(tr("where_modal.advanced_mode_check")) + "###WhereAdvExprCheck";
    if (ImGui::Checkbox(advExprCheckLabel.c_str(), &m_editingPredicate->isCustomExpression))
    {
        if (m_editingPredicate->isCustomExpression)
        {
            ImGui::SetWindowSize(ImVec2(860.0f, 440.0f));
            if (m_editingPredicate->customSqlCondition.empty() && m_editingPredicate->connectedSrcPinId != 0)
            {
                std::string initExpr = modalTargetDisplay + " " +
                                       std::string(cppsqlx::toSQL(m_editingPredicate->op)) + " " +
                                       m_editingPredicate->value;
                copyStringToBuffer(m_whereExprFormulaBuf, initExpr);
            }
        }
        else
        {
            ImGui::SetWindowSize(ImVec2(540.0f, 290.0f));
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (!m_editingPredicate->isCustomExpression)
        renderSimplePredicateEditor(modalTargetDisplay);
    else
        renderAdvancedPredicateEditor();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + availX - 230.0f);
    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        std::memset(m_whereExprFormulaBuf, 0, sizeof(m_whereExprFormulaBuf));
        m_showPredicateModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    const bool canSavePredicate = !m_editingPredicate->useParameter || !m_editingPredicate->parameterName.empty();
    if (!canSavePredicate)
        ImGui::BeginDisabled();
    if (ImGui::Button(tr("btn.save"), ImVec2(120.0f, 0.0f)))
    {
        if (m_editingPredicate->isCustomExpression)
        {
            m_editingPredicate->customSqlCondition = std::string(m_whereExprFormulaBuf);
            std::memset(m_whereExprFormulaBuf, 0, sizeof(m_whereExprFormulaBuf));
        }
        else
        {
            m_editingPredicate->targetColumn = modalTargetDisplay;
        }
        m_showPredicateModal = false;
        ImGui::CloseCurrentPopup();
    }
    if (!canSavePredicate)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::renderSqlFunctionsCatalogPane(const std::function<void(const std::string &, bool, bool)> &onSelectFunction)
{
    static int s_selectedSqlCatIdx = 0;
    static char s_funcSearchBuf[128] = "";

    const auto &categories = dizui::sql::getAllCategories();
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::BeginCombo("##SqlFuncCatCombo", tr(dizui::sql::getCategoryTranslationKey(categories[s_selectedSqlCatIdx]))))
    {
        for (int cIdx = 0; cIdx < static_cast<int>(categories.size()); ++cIdx)
        {
            bool isSel = (s_selectedSqlCatIdx == cIdx);
            if (ImGui::Selectable(tr(dizui::sql::getCategoryTranslationKey(categories[cIdx])), isSel))
                s_selectedSqlCatIdx = cIdx;
        }
        ImGui::EndCombo();
    }

    ImGui::SetNextItemWidth(-1.0f);
    ImGui::InputTextWithHint("##SqlFuncSearchInput", tr("expr_modal.search_func_hint"), s_funcSearchBuf, IM_ARRAYSIZE(s_funcSearchBuf));
    ImGui::Spacing();
    ImGui::Separator();

    ImGui::BeginChild("SqlFuncFilteredList", ImVec2(0.0f, 0.0f), false);
    std::string searchLower(s_funcSearchBuf);
    std::transform(searchLower.begin(), searchLower.end(), searchLower.begin(), ::tolower);
    dizui::sql::SqlCategory activeCat = categories[s_selectedSqlCatIdx];

    for (const auto &fn : dizui::sql::getSqlFunctionsCatalog())
    {
        if (activeCat != dizui::sql::SqlCategory::All && fn.category != activeCat)
            continue;

        if (!searchLower.empty())
        {
            std::string lblLower(fn.label);
            std::transform(lblLower.begin(), lblLower.end(), lblLower.begin(), ::tolower);
            if (lblLower.find(searchLower) == std::string::npos)
                continue;
        }

        if (ImGui::Selectable(fn.label))
            onSelectFunction(fn.snippet, fn.isAggregate, fn.isWindow);

        ImGui::SetItemTooltip("%s\n(%s)", tr(fn.descKey), fn.snippet);
    }
    ImGui::EndChild();
}

void Application::renderExpressionEditorModal()
{
    static FormulaCursorState s_exprCursorState{};

    std::string exprModalTitle = std::string(tr("expr_modal.title")) + "###ExprEditorModal";
    if (m_showExpressionModal)
    {
        ImGui::OpenPopup(exprModalTitle.c_str());
        s_exprCursorState.cursorPos = static_cast<int>(std::strlen(m_exprFormulaBuf));
        s_exprCursorState.pendingCursorPos = -1;
    }

    ImGui::SetNextWindowSize(ImVec2(1220.0f, 820.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(680.0f, 400.0f), ImVec2(1600.0f, 900.0f));

    if (!ImGui::BeginPopupModal(exprModalTitle.c_str(), &m_showExpressionModal, ImGuiWindowFlags_None))
        return;

    dizui::icons::drawIconLabel(ICON_LC_CPU, tr("expr_modal.subtitle"), ImVec4(0.95f, 0.75f, 0.25f, 1.0f));
    ImGui::Separator();
    ImGui::Spacing();

    ImGui::AlignTextToFramePadding();
    ImGui::Text("%s", tr("expr_modal.alias_label"));
    ImGui::SameLine();
    ImGui::SetNextItemWidth(260.0f);
    ImGui::InputTextWithHint("##ExprAliasInput", tr("expr_modal.alias_hint"), m_exprAliasBuf, IM_ARRAYSIZE(m_exprAliasBuf));

    ImGui::SameLine(0.0f, 20.0f);
    std::string aggCheckLabel = std::string(tr("expr_modal.aggregate_check")) + "###ExprAggCheck";
    if (ImGui::Checkbox(aggCheckLabel.c_str(), &m_exprIsAggregate) && m_exprIsAggregate)
        m_exprIsWindow = false;

    ImGui::SameLine(0.0f, 20.0f);
    std::string winCheckLabel = std::string(tr("expr_modal.window_check")) + "###ExprWinCheck";
    if (ImGui::Checkbox(winCheckLabel.c_str(), &m_exprIsWindow) && m_exprIsWindow)
        m_exprIsAggregate = false;

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    float bodyHeight = ImGui::GetContentRegionAvail().y - 45.0f;

    auto onInsert = [&](const std::string &snippet)
    {
        insertSqlSnippet(m_exprFormulaBuf, s_exprCursorState, snippet);
    };

    // Colonne 1 (gauche) : Colonnes du graphe disponibles
    ImGui::BeginChild("ExprFieldsPalette", ImVec2(240.0f, bodyHeight), true);
    ImGui::TextColored(ImVec4(0.35f, 0.75f, 1.0f, 1.0f), "%s", tr("where_modal.graph_fields_header"));
    ImGui::Separator();
    ImGui::Spacing();
    renderGraphFieldsPalette(onInsert, true);
    ImGui::EndChild();

    ImGui::SameLine();

    // Colonne 2 (centre) : Éditeur de formule SQL
    float rightColWidth = 260.0f;
    float centerWidth = ImGui::GetContentRegionAvail().x - rightColWidth - ImGui::GetStyle().ItemSpacing.x;
    if (centerWidth < 220.0f)
        centerWidth = 220.0f;

    ImGui::BeginChild("ExprEditorZone", ImVec2(centerWidth, bodyHeight), true);
    ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.45f, 1.0f), "%s", tr("expr_modal.formula_header"));
    ImGui::Separator();
    ImGui::Spacing();

    float textAreaHeight = ImGui::GetContentRegionAvail().y - 35.0f;
    ImGui::InputTextMultiline(
        "##ExprFormulaMultiline",
        m_exprFormulaBuf,
        IM_ARRAYSIZE(m_exprFormulaBuf),
        ImVec2(-1.0f, textAreaHeight),
        ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackAlways,
        formulaCursorCallback,
        &s_exprCursorState);

    if (s_exprCursorState.pendingCursorPos >= 0)
    {
        ImGui::SetKeyboardFocusHere(-1);
        s_exprCursorState.needsRefocus = false;
    }

    ImGui::TextDisabled("%s", tr("expr_modal.formula_tip"));
    ImGui::EndChild();

    ImGui::SameLine();

    // Colonne 3 (droite) : Catalogue des fonctions SQL
    ImGui::BeginChild("ExprFunctionsZone", ImVec2(260.0f, bodyHeight), true);
    ImGui::TextColored(ImVec4(0.75f, 0.55f, 1.0f, 1.0f), "%s", tr("expr_modal.functions_header"));
    ImGui::Separator();
    ImGui::Spacing();
    renderSqlFunctionsCatalogPane([&](const std::string &snippet, bool isAggregate, bool isWindow)
                                  {
                                      onInsert(snippet);
                                      if (isAggregate)
                                      {
                                          m_exprIsAggregate = true;
                                          m_exprIsWindow = false;
                                      }
                                      else if (isWindow)
                                      {
                                          m_exprIsWindow = true;
                                          m_exprIsAggregate = false;
                                      } });
    ImGui::EndChild();

    // Pied de page : Annuler / Valider
    ImGui::Separator();
    float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 230.0f);

    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_showExpressionModal = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::SameLine();

    bool isValid = (std::strlen(m_exprAliasBuf) > 0) && (std::strlen(m_exprFormulaBuf) > 0);
    if (!isValid)
        ImGui::BeginDisabled();

    if (ImGui::Button(tr("btn.confirm"), ImVec2(120.0f, 0.0f)))
    {
        std::string aliasStr(m_exprAliasBuf);
        std::string formulaStr(m_exprFormulaBuf);

        bool detectedOver = (formulaStr.find("OVER") != std::string::npos || formulaStr.find("over") != std::string::npos);
        bool finalIsWin = m_exprIsWindow || detectedOver;
        bool finalIsAgg = finalIsWin ? false : m_exprIsAggregate;

        if (m_editingProjectionIndex >= 0 && m_editingProjectionIndex < static_cast<int>(m_projectionItems.size()))
        {
            auto &target = m_projectionItems[m_editingProjectionIndex];
            target.alias = aliasStr;
            target.sqlExpression = formulaStr;
            target.isAggregate = finalIsAgg;
            target.isCustomExpression = true;
            target.isWindowFunction = finalIsWin;
        }
        else
        {
            uintptr_t nextId = m_projectionItems.size() + 70000;
            m_projectionItems.push_back(VisualProjectionItem{
                nextId, aliasStr, formulaStr, finalIsAgg, true, 0, finalIsWin});
            m_hasProjectionNode = true;
        }

        m_showExpressionModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!isValid)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}

void Application::openCtePreviewModal(const std::string &cteQueryName)
{
    m_previewCteName = cteQueryName;
    m_previewCteSql.clear();
    m_previewCteNodes.clear();
    m_previewCteLinks.clear();
    m_previewCtePredicates.clear();
    m_previewCteProjections.clear();

    if (m_ctePreviewContext)
    {
        ed::DestroyEditor(m_ctePreviewContext);
        m_ctePreviewContext = nullptr;
    }

    ed::Config cfg;
    cfg.SettingsFile = nullptr;
    cfg.NavigateButtonIndex = 1;
    cfg.ContextMenuButtonIndex = 2;
    cfg.EnableSmoothZoom = true;
    m_ctePreviewContext = ed::CreateEditor(&cfg);

    ed::SetCurrentEditor(m_queryContext);
    ed::Style mainStyle = ed::GetStyle();
    ed::SetCurrentEditor(m_ctePreviewContext);
    ed::GetStyle() = mainStyle;
    ed::SetCurrentEditor(nullptr);

    if (const SavedQuery *foundQuery = findSavedQuery(cteQueryName))
    {
        m_previewCteSql = foundQuery->sql;

        auto backupNodes = m_visualQueryNodes;
        auto backupLinks = m_visualQueryLinks;
        auto backupPreds = m_visualQueryPredicates;
        auto backupProjs = m_projectionItems;
        bool backupHasProj = m_hasProjectionNode;
        bool backupCentering = m_needsQueryCentering;

        ed::SetCurrentEditor(m_ctePreviewContext);
        loadQueryIntoVisualDesigner(*foundQuery);
        ed::SetCurrentEditor(nullptr);

        m_previewCteNodes = m_visualQueryNodes;
        m_previewCteLinks = m_visualQueryLinks;
        m_previewCtePredicates = m_visualQueryPredicates;
        m_previewCteProjections = m_projectionItems;

        for (auto &n : m_previewCteNodes)
            n.needsPositionInitialization = true;
        for (auto &p : m_previewCtePredicates)
            p.needsPositionInitialization = true;

        m_visualQueryNodes = std::move(backupNodes);
        m_visualQueryLinks = std::move(backupLinks);
        m_visualQueryPredicates = std::move(backupPreds);
        m_projectionItems = std::move(backupProjs);
        m_hasProjectionNode = backupHasProj;
        m_needsQueryCentering = backupCentering;
    }

    m_needsCtePreviewCentering = true;
    m_showCtePreviewModal = true;
}

void Application::renderCtePreviewNodes()
{
    for (auto &node : m_previewCteNodes)
    {
        if (node.needsPositionInitialization)
        {
            node.needsPositionInitialization = false;
            ed::SetNodePosition(node.id, node.position);
        }

        if (node.isCTE)
            ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(0.95f, 0.70f, 0.25f, 0.90f));

        ed::BeginNode(node.id);
        ImGui::BeginGroup();

        if (node.isCTE)
            dizui::icons::drawIconLabel(ICON_LC_FILE_TEXT, ("CTE: " + node.datasetName).c_str(), ImVec4(0.95f, 0.70f, 0.25f, 1.0f));
        else
            dizui::icons::drawIconLabel(ICON_LC_DATABASE,
                                        (std::string(tr("node.table_prefix")) + ": " + node.datasetName).c_str(),
                                        ImVec4(0.3f, 0.75f, 1.0f, 1.0f));

        ImGui::TextDisabled("  %s : %s", tr("node.alias_label"), node.alias.c_str());
        ImGui::Spacing();
        ImGui::Dummy(ImVec2(0.0f, 2.0f));

        auto drawPreviewCol = [&](size_t idx, const std::string &cName, const std::string &cType)
        {
            uintptr_t inPin = (node.id * 1000) + idx;
            uintptr_t outPin = inPin + 500;

            ed::BeginPin(inPin, ed::PinKind::Input);
            bool checked = node.selectedColumns.contains(idx);
            ImGui::TextColored(checked ? ImVec4(0.35f, 0.85f, 0.45f, 1.0f) : ImVec4(0.55f, 0.58f, 0.65f, 1.0f),
                               "%s %s", checked ? "[x]" : "[ ]", cName.c_str());
            ed::EndPin();

            ImGui::SameLine(170.0f);
            ImGui::TextDisabled(": %s", cType.c_str());

            ImGui::SameLine(275.0f);
            ed::BeginPin(outPin, ed::PinKind::Output);
            ImGui::TextColored(dizui::icons::Niagara, "%s", ICON_LC_CHEVRON_RIGHT);
            ed::EndPin();
        };

        if (node.isCTE)
        {
            if (const SavedQuery *sq = findSavedQuery(node.datasetName))
            {
                for (size_t idx = 0; idx < sq->outputSchema.size(); ++idx)
                    drawPreviewCol(idx, sq->outputSchema[idx].name, sq->outputSchema[idx].dataType);
            }
        }
        else if (m_activeProject && m_activeProject->datasets().contains(node.datasetName))
        {
            const auto &ds = m_activeProject->datasets().at(node.datasetName);
            for (const auto &[idx, colObj] : ds.columns())
                drawPreviewCol(idx, colObj.name(), colObj.type());
        }

        ImGui::EndGroup();
        ed::EndNode();
        if (node.isCTE)
            ed::PopStyleColor();
    }
}

void Application::renderCtePreviewPredicates()
{
    for (auto &pred : m_previewCtePredicates)
    {
        if (pred.needsPositionInitialization)
        {
            pred.needsPositionInitialization = false;
            ed::SetNodePosition(pred.id, pred.position);
        }

        ed::BeginNode(pred.id);
        dizui::icons::drawIconLabel(ICON_LC_FILTER, tr("filter.node_title"), ImVec4(0.95f, 0.65f, 0.25f, 1.0f));
        uintptr_t predInPin = pred.id + 500000;
        ed::BeginPin(predInPin, ed::PinKind::Input);
        ImGui::Text("%s  '%s'", pred.targetColumn.c_str(), pred.value.c_str());
        ed::EndPin();
        ed::EndNode();

        if (pred.connectedSrcPinId != 0)
            ed::Link(pred.id + 80000, pred.connectedSrcPinId, predInPin, ImVec4(1.0f, 1.0f, 1.0f, 0.8f), 2.0f);
    }
}

void Application::renderCtePreviewLinks()
{
    for (const auto &link : m_previewCteLinks)
    {
        const char *joinLabel = "INNER JOIN";
        ImVec4 joinColor(1.0f, 0.80f, 0.20f, 1.0f);

        if (link.type == cppsqlx::JoinType::LEFT)
        {
            joinLabel = "LEFT JOIN";
            joinColor = ImVec4(0.35f, 0.75f, 1.0f, 1.0f);
        }
        else if (link.type == cppsqlx::JoinType::RIGHT)
        {
            joinLabel = "RIGHT JOIN";
            joinColor = ImVec4(0.75f, 0.55f, 0.95f, 1.0f);
        }
        else if (link.type == cppsqlx::JoinType::FULL)
        {
            joinLabel = "FULL JOIN";
            joinColor = ImVec4(0.95f, 0.55f, 0.35f, 1.0f);
        }

        if (m_needsCtePreviewCentering)
        {
            ImVec2 posA = ed::GetNodePosition(link.startPinId / 1000);
            ImVec2 posB = ed::GetNodePosition(link.endPinId / 1000);
            ImVec2 midPos((posA.x + posB.x) * 0.5f + 110.0f, (posA.y + posB.y) * 0.5f + 40.0f);
            ed::SetNodePosition(link.centralNodeId, midPos);
        }

        ed::PushStyleColor(ed::StyleColor_NodeBg, ImVec4(0.14f, 0.17f, 0.22f, 0.95f));
        ed::PushStyleColor(ed::StyleColor_NodeBorder, joinColor);

        ed::BeginNode(link.centralNodeId);
        ed::BeginPin(link.leftPinId, ed::PinKind::Input);
        ImGui::TextColored(dizui::icons::Niagara, "%s", ICON_LC_GIT_MERGE);
        ed::EndPin();

        ImGui::SameLine();
        ImGui::TextColored(joinColor, "%s", joinLabel);

        ImGui::SameLine();
        ed::BeginPin(link.rightPinId, ed::PinKind::Output);
        ImGui::TextColored(dizui::icons::Niagara, "%s", ICON_LC_CHEVRON_RIGHT);
        ed::EndPin();
        ed::EndNode();

        ed::PopStyleColor(2);

        ed::Link(link.id, link.startPinId, link.leftPinId, joinColor, 2.5f);
        ed::Link(link.id + 50000, link.rightPinId, link.endPinId, joinColor, 2.5f);
    }
}

void Application::renderCtePreviewProjection()
{
    if (m_previewCteProjections.empty())
        return;

    if (m_needsCtePreviewCentering)
    {
        float maxX = 400.0f;
        float avgY = 100.0f;
        for (const auto &n : m_previewCteNodes)
        {
            if (n.position.x + 350.0f > maxX)
                maxX = n.position.x + 350.0f;
            avgY = n.position.y;
        }
        ed::SetNodePosition(999999, ImVec2(maxX, avgY));
    }

    ed::BeginNode(999999);
    dizui::icons::drawIconLabel(ICON_LC_LAYERS, tr("projection.node_title"), ImVec4(0.35f, 0.85f, 0.45f, 1.0f));
    ImGui::Spacing();
    ImGui::Dummy(ImVec2(0.0f, 2.0f));

    for (const auto &proj : m_previewCteProjections)
        ImGui::Text("%s", proj.sqlExpression.c_str());

    ed::EndNode();
}

void Application::renderCtePreviewGraph()
{
    ImGui::BeginChild("CtePreviewCanvasChild", ImVec2(-1.0f, -1.0f), true,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);

    ed::SetCurrentEditor(m_ctePreviewContext);
    ed::Begin("CtePreviewGraph");

    renderCtePreviewNodes();
    renderCtePreviewPredicates();
    renderCtePreviewLinks();
    renderCtePreviewProjection();

    if (m_needsCtePreviewCentering)
    {
        ed::NavigateToContent(0.0f);
        m_needsCtePreviewCentering = false;
    }

    ed::End();
    ed::SetCurrentEditor(nullptr);
    ImGui::EndChild();
}

void Application::renderCtePreviewModal()
{
    std::string ctePreviewTitle = std::string(tr("cte_preview.modal_title")) + "###CtePreviewModal";

    if (m_showCtePreviewModal)
    {
        ImGui::OpenPopup(ctePreviewTitle.c_str());
        m_showCtePreviewModal = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(980.0f, 640.0f), ImGuiCond_Appearing);

    bool isOpen = true;
    if (!ImGui::BeginPopupModal(ctePreviewTitle.c_str(), &isOpen))
        return;

    if (!isOpen)
        ImGui::CloseCurrentPopup();

    dizui::icons::drawIconLabel(ICON_LC_FILE_TEXT,
                                (std::string(tr("cte_preview.subquery_label")) + " : " + m_previewCteName).c_str(),
                                ImVec4(0.95f, 0.70f, 0.25f, 1.0f));

    float rightBtnWidth = 295.0f;
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - rightBtnWidth + 16.0f);
    if (dizui::icons::button(ICON_LC_FOLDER_OPEN, tr("cte_preview.btn_open_edit"), "###CteOpenEditBtn", ImVec2(185.0f, 26.0f)))
    {
        if (const SavedQuery *foundQuery = findSavedQuery(m_previewCteName))
            loadQueryIntoVisualDesigner(*foundQuery);

        m_showCtePreviewModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.75f, 0.25f, 0.25f, 0.90f));
    if (ImGui::Button(tr("btn.close"), ImVec2(95.0f, 26.0f)))
    {
        m_showCtePreviewModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::PopStyleColor();

    ImGui::Separator();

    if (m_previewCteNodes.empty())
    {
        ImGui::TextDisabled("%s", tr("cte_preview.no_visual_graph"));
        std::string sqlBuf = m_previewCteSql;
        ImGui::InputTextMultiline("##CtePreviewSqlOnly", sqlBuf.data(), sqlBuf.size() + 1, ImVec2(-1.0f, -1.0f), ImGuiInputTextFlags_ReadOnly);
    }
    else
    {
        renderCtePreviewGraph();
    }

    ImGui::EndPopup();
}
