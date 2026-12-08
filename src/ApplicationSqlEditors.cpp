#include "Application.hpp"
#include <Localization.hpp>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include "SqlEditorHelpers.hpp"
#include <imgui_internal.h>
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace
{
    std::string toLowerAscii(const std::string &s)
    {
        std::string low = s;
        for (char &c : low)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return low;
    }

    // Résout les alias présents dans la requête SQL (ex: "t_employes AS emp" -> emp => t_employes)
    std::string resolveSqlAliasSource(const std::string &fullText, const std::string &qualifier)
    {
        std::string lowQual = toLowerAscii(qualifier);
        std::istringstream iss(fullText);
        std::vector<std::string> words;
        std::string w;

        while (iss >> w)
        {
            while (!w.empty() && (w.back() == ',' || w.back() == ')' || w.back() == ';'))
                w.pop_back();
            words.push_back(w);
        }

        for (size_t i = 0; i + 1 < words.size(); ++i)
        {
            std::string cur = toLowerAscii(words[i]);
            std::string next = toLowerAscii(words[i + 1]);
            if (cur == "as" && i > 0 && next == lowQual)
                return words[i - 1];
            if (next == lowQual && cur != "from" && cur != "join" && cur != "select")
                return words[i];
        }

        return qualifier;
    }

    ImVec2 computeCursorScreenOffset(const std::string &fullText, int cursor)
    {
        std::string textBeforeCursor = fullText.substr(0, cursor);
        int lineCount = 0;
        for (char c : textBeforeCursor)
        {
            if (c == '\n')
                ++lineCount;
        }

        size_t lastNewline = textBeforeCursor.find_last_of('\n');
        std::string currentLineText = (lastNewline == std::string::npos)
                                          ? textBeforeCursor
                                          : textBeforeCursor.substr(lastNewline + 1);

        return ImVec2(ImGui::CalcTextSize(currentLineText.c_str()).x,
                      (lineCount + 1) * ImGui::GetTextLineHeight());
    }
}

bool Application::hasActiveDatabaseConnection() const
{
    return m_activeProject &&
           m_activeProject->logicalConnections().contains(m_selectedGateway) &&
           m_activeProject->logicalConnections().at(m_selectedGateway).environments().contains(m_selectedContext);
}

void Application::renderQueryTextToolbar(bool hasConnection, bool hasSql)
{
    if (!hasConnection || !hasSql)
        ImGui::BeginDisabled();

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.58f, 0.30f, 0.90f));
    if (dizui::icons::button(ICON_LC_PLAY, tr("sql_editor.btn_run"), "###RunRawSqlBtn", ImVec2(220.0f, 28.0f)))
        executeRawSqlQuery(std::string(m_rawSqlEditorBuf.data()));
    ImGui::PopStyleColor();

    if (!hasConnection || !hasSql)
        ImGui::EndDisabled();

    ImGui::SameLine();
    if (dizui::icons::button(ICON_LC_TRASH, tr("sql_editor.btn_clear"), "###ClearRawSqlBtn", ImVec2(100.0f, 28.0f)))
    {
        m_rawSqlEditorBuf.fill('\0');
        m_showSqlAutocomplete = false;
    }

    ImGui::SameLine();
    if (!hasSql)
        ImGui::BeginDisabled();
    if (dizui::icons::button(ICON_LC_ALIGN_LEFT, tr("sql_editor.btn_format"), "###FormatRawSqlBtn", ImVec2(115.0f, 28.0f)))
    {
        std::string formatted = dizui::sql::formatRawSqlQuery(std::string(m_rawSqlEditorBuf.data()));
        std::snprintf(m_rawSqlEditorBuf.data(), m_rawSqlEditorBuf.size(), "%s", formatted.c_str());
    }
    if (!hasSql)
        ImGui::EndDisabled();

    ImGui::SameLine();
    if (dizui::icons::button(ICON_LC_COPY, tr("sql_editor.btn_copy_designer"), "###CopyFromDesignerBtn", ImVec2(215.0f, 28.0f)))
    {
        std::string compiled = compileVisualGraphToSelectQuery().toSQL();
        std::snprintf(m_rawSqlEditorBuf.data(), m_rawSqlEditorBuf.size(), "%s", compiled.c_str());
    }

    ImGui::SameLine();
    ImGui::TextDisabled("  |  %s : %s [%s]  |  %s",
                        tr("sql_editor.target_label"),
                        m_selectedGateway.empty() ? tr("sql_editor.none_fem") : m_selectedGateway.c_str(),
                        m_selectedContext.empty() ? tr("status.none") : m_selectedContext.c_str(),
                        tr("sql_editor.autocomplete_hint"));
}

std::vector<Application::SqlCompletionCandidate> Application::collectSqlAutocompleteCandidates(
    const std::string &fullText, int cursor, int &outReplaceStart) const
{
    int tokenStart = cursor;
    while (tokenStart > 0 && (std::isalnum(static_cast<unsigned char>(fullText[tokenStart - 1])) ||
                              fullText[tokenStart - 1] == '_' || fullText[tokenStart - 1] == '.'))
    {
        --tokenStart;
    }

    std::string currentToken = fullText.substr(tokenStart, cursor - tokenStart);
    std::string qualifier;
    std::string prefix = currentToken;
    outReplaceStart = tokenStart;

    size_t dotPos = currentToken.find_last_of('.');
    if (dotPos != std::string::npos)
    {
        qualifier = currentToken.substr(0, dotPos);
        prefix = currentToken.substr(dotPos + 1);
        outReplaceStart = tokenStart + static_cast<int>(dotPos) + 1;
    }

    std::string lowPrefix = toLowerAscii(prefix);

    // Si aucun point et préfixe vide (sauf ouverture manuelle Ctrl+Espace), pas de complétion
    if (dotPos == std::string::npos && prefix.empty() &&
        !(ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Space, false)))
    {
        return {};
    }

    std::vector<SqlCompletionCandidate> candidates;

    if (!qualifier.empty())
    {
        std::string resolvedSourceName = resolveSqlAliasSource(fullText, qualifier);
        std::string shortSourceName = resolvedSourceName;
        if (size_t schemaDot = shortSourceName.find_last_of('.'); schemaDot != std::string::npos)
            shortSourceName = shortSourceName.substr(schemaDot + 1);

        std::string lowResolved = toLowerAscii(resolvedSourceName);
        std::string lowShort = toLowerAscii(shortSourceName);

        if (m_activeProject)
        {
            for (const auto &[dsName, dsObj] : m_activeProject->datasets())
            {
                std::string lowDs = toLowerAscii(dsName);
                if (lowDs != lowResolved && lowDs != lowShort)
                    continue;

                for (const auto &[idx, col] : dsObj.columns())
                {
                    (void)idx;
                    if (lowPrefix.empty() || toLowerAscii(col.name()).find(lowPrefix) != std::string::npos)
                        candidates.push_back({col.name(), dsName + " (" + col.type() + ")", false});
                }
            }
        }

        for (const auto &sq : m_savedQueries)
        {
            if (toLowerAscii(sq.name) != lowResolved)
                continue;

            for (const auto &col : sq.outputSchema)
            {
                if (lowPrefix.empty() || toLowerAscii(col.name).find(lowPrefix) != std::string::npos)
                    candidates.push_back({col.name, "CTE " + sq.name + " (" + col.dataType + ")", false});
            }
        }
    }
    else
    {
        if (m_activeProject)
        {
            for (const auto &[dsName, dsObj] : m_activeProject->datasets())
            {
                if (lowPrefix.empty() || toLowerAscii(dsName).find(lowPrefix) != std::string::npos)
                    candidates.push_back({dsName, "Table", true});

                for (const auto &[idx, col] : dsObj.columns())
                {
                    (void)idx;
                    if (!lowPrefix.empty() && toLowerAscii(col.name()).find(lowPrefix) != std::string::npos)
                        candidates.push_back({col.name(), dsName + " (" + col.type() + ")", false});
                }
            }
        }

        for (const auto &sq : m_savedQueries)
        {
            if (lowPrefix.empty() || toLowerAscii(sq.name).find(lowPrefix) != std::string::npos)
                candidates.push_back({sq.name, tr("sql_editor.autocomplete_cte_detail"), true});
        }
    }

    return candidates;
}

void Application::renderSqlAutocompletePopup(
    const std::vector<SqlCompletionCandidate> &candidates,
    const ImVec2 &popupPos,
    int replaceStart,
    int cursor)
{
    int totalCandidates = static_cast<int>(candidates.size());
    if (m_sqlAutocompleteSelectedIdx >= totalCandidates)
        m_sqlAutocompleteSelectedIdx = 0;

    ImGui::SetNextWindowPos(popupPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(340.0f, std::min(190.0f, totalCandidates * 24.0f + 16.0f)));

    ImGuiWindowFlags popupFlags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                  ImGuiWindowFlags_NoFocusOnAppearing;

    if (ImGui::Begin("##SqlAutocompletePopup", nullptr, popupFlags))
    {
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow))
            m_sqlAutocompleteSelectedIdx = (m_sqlAutocompleteSelectedIdx + 1) % totalCandidates;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow))
            m_sqlAutocompleteSelectedIdx = (m_sqlAutocompleteSelectedIdx - 1 + totalCandidates) % totalCandidates;
        if (ImGui::IsKeyPressed(ImGuiKey_Escape))
            m_showSqlAutocomplete = false;

        bool acceptCurrent = (!ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Enter, false));

        for (int idx = 0; idx < totalCandidates; ++idx)
        {
            const auto &cand = candidates[idx];
            bool isSel = (idx == m_sqlAutocompleteSelectedIdx);

            ImGui::PushID(idx);
            const char *icon = cand.isTableOrCte ? ICON_LC_DATABASE : ICON_LC_COLUMNS;
            dizui::icons::drawGlyph(icon);
            ImGui::SameLine();

            if (ImGui::Selectable(cand.label.c_str(), isSel, ImGuiSelectableFlags_AllowDoubleClick) || (isSel && acceptCurrent))
            {
                m_sqlPendingInsertion = cand.label;
                m_sqlReplaceStartPos = replaceStart;
                m_sqlReplaceEndPos = cursor;
                m_showSqlAutocomplete = false;
            }

            if (isSel)
                ImGui::SetScrollHereY();

            ImGui::SameLine(190.0f);
            ImGui::TextDisabled("%s", cand.detail.c_str());
            ImGui::PopID();
        }
    }
    ImGui::End();
}

void Application::renderSqlAutocomplete(const ImVec2 &textStartPos)
{
    if (!m_showSqlAutocomplete)
        return;

    std::string fullText(m_rawSqlEditorBuf.data());
    int cursor = std::clamp(m_sqlEditorCursorPos, 0, static_cast<int>(fullText.size()));
    int replaceStart = cursor;

    auto candidates = collectSqlAutocompleteCandidates(fullText, cursor, replaceStart);
    if (candidates.empty())
    {
        m_showSqlAutocomplete = false;
        return;
    }

    ImVec2 offset = computeCursorScreenOffset(fullText, cursor);
    ImVec2 popupPos(textStartPos.x + offset.x, textStartPos.y + offset.y + 4.0f);
    renderSqlAutocompletePopup(candidates, popupPos, replaceStart, cursor);
}

void Application::renderQueryTextEditor()
{
    ImGui::Spacing();

    bool hasConnection = hasActiveDatabaseConnection();
    bool hasSql = (std::strlen(m_rawSqlEditorBuf.data()) > 0);

    renderQueryTextToolbar(hasConnection, hasSql);
    ImGui::Separator();
    ImGui::Spacing();

    ImVec2 availSize = ImGui::GetContentRegionAvail();
    if (availSize.y < 100.0f)
        availSize.y = 100.0f;

    dizui::sql::SqlEditorCallbackUserData cbData{
        &m_sqlEditorCursorPos,
        &m_sqlEditorSelectionStart,
        &m_sqlEditorSelectionEnd,
        &m_sqlPendingInsertion,
        m_sqlReplaceStartPos,
        m_sqlReplaceEndPos};

    ImGuiInputTextFlags editorFlags = ImGuiInputTextFlags_AllowTabInput | ImGuiInputTextFlags_CallbackAlways;
    const ImVec2 baseFramePad = ImGui::GetStyle().FramePadding;
    const ImVec2 editorFramePad(48.0f, baseFramePad.y);

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, editorFramePad);
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    bool textModified = ImGui::InputTextMultiline(
        "##RawSqlTextEditor",
        m_rawSqlEditorBuf.data(),
        m_rawSqlEditorBuf.size(),
        availSize,
        editorFlags,
        dizui::sql::sqlTextEditorCallback,
        &cbData);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();

    bool isEditorFocused = ImGui::IsItemFocused();

    bool copyModifier = ImGui::GetIO().KeyCtrl;
#ifdef __APPLE__
    copyModifier = ImGui::GetIO().KeySuper;
#endif
    if (isEditorFocused && copyModifier && ImGui::IsKeyPressed(ImGuiKey_C, false))
        copySqlEditorSelectionToClipboard();

    if (isEditorFocused && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Enter, false))
    {
        if (hasConnection && hasSql)
        {
            m_showSqlAutocomplete = false;
            executeRawSqlQuery(std::string(m_rawSqlEditorBuf.data()));
        }
    }

    if (isEditorFocused && ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Space, false))
    {
        m_showSqlAutocomplete = true;
        m_sqlAutocompleteSelectedIdx = 0;
    }

    if (textModified && isEditorFocused)
    {
        m_showSqlAutocomplete = true;
        m_sqlAutocompleteSelectedIdx = 0;
    }

    // Superposition de la coloration syntaxique synchronisée avec le scroll interne
    ImVec2 editorMin = ImGui::GetItemRectMin();
    ImVec2 editorMax = ImGui::GetItemRectMax();
    ImVec2 framePad = editorFramePad;

    float scrollX = 0.0f;
    float scrollY = 0.0f;
    if (ImGuiWindow *parentWin = ImGui::GetCurrentWindow())
    {
        for (int i = parentWin->DC.ChildWindows.Size - 1; i >= 0; --i)
        {
            ImGuiWindow *child = parentWin->DC.ChildWindows[i];
            if (child && std::strstr(child->Name, "##RawSqlTextEditor") != nullptr)
            {
                scrollX = child->Scroll.x;
                scrollY = child->Scroll.y;
                break;
            }
        }
    }

    ImVec2 textStartPos(editorMin.x + framePad.x - scrollX, editorMin.y + framePad.y - scrollY);
    ImDrawList *drawList = ImGui::GetWindowDrawList();

    // Fixed gutter on the left; only the SQL text scrolls horizontally.
    const ImVec2 gutterMin(editorMin.x + baseFramePad.x, editorMin.y + baseFramePad.y);
    const ImVec2 gutterMax(editorMin.x + framePad.x - 4.0f, editorMax.y - baseFramePad.y);
    drawList->PushClipRect(gutterMin, gutterMax, true);
    drawList->AddRectFilled(gutterMin, gutterMax, ImGui::GetColorU32(ImGuiCol_ChildBg));

    const float lineHeight = ImGui::GetTextLineHeight();
    const std::string sqlText(m_rawSqlEditorBuf.data());
    const size_t lineCount = 1 + static_cast<size_t>(std::count(sqlText.begin(), sqlText.end(), '\n'));
    const size_t firstVisibleLine = static_cast<size_t>(std::max(0.0f, std::floor(scrollY / lineHeight)));
    const size_t visibleLineCount = static_cast<size_t>(std::ceil((editorMax.y - editorMin.y) / lineHeight)) + 2;
    const size_t lastVisibleLine = std::min(lineCount, firstVisibleLine + visibleLineCount);
    for (size_t line = firstVisibleLine; line < lastVisibleLine; ++line)
    {
        const std::string number = std::to_string(line + 1);
        const ImVec2 numberSize = ImGui::CalcTextSize(number.c_str());
        const ImVec2 numberPos(gutterMax.x - numberSize.x - 6.0f,
                               textStartPos.y + static_cast<float>(line) * lineHeight);
        drawList->AddText(numberPos, ImGui::GetColorU32(ImGuiCol_TextDisabled), number.c_str());
    }
    drawList->PopClipRect();

    drawList->PushClipRect(
        ImVec2(editorMin.x + framePad.x, editorMin.y + framePad.y),
        ImVec2(editorMax.x - framePad.x, editorMax.y - framePad.y),
        true);
    dizui::sql::renderSqlSyntaxHighlightOverlay(drawList, textStartPos, m_rawSqlEditorBuf.data(), ImGui::GetFont(), ImGui::GetFontSize());
    drawList->PopClipRect();

    renderSqlAutocomplete(textStartPos);
}

void Application::executeRawSqlQuery(const std::string &sqlText)
{
    m_executionError.clear();
    m_queryResultHeaders.clear();
    m_queryResultRows.clear();

    if (!m_activeProject || !m_activeProject->logicalConnections().contains(m_selectedGateway))
    {
        m_executionError = tr("sql_exec.no_gateway");
        m_showQueryResultsPanel = true;
        m_focusQueryResultsTab = true;
        return;
    }

    const auto &gw = m_activeProject->logicalConnections().at(m_selectedGateway);
    if (!gw.environments().contains(m_selectedContext))
    {
        m_executionError = tr("sql_exec.env_not_found");
        m_showQueryResultsPanel = true;
        m_focusQueryResultsTab = true;
        return;
    }

    const auto &phys = gw.environments().at(m_selectedContext);
    cppsqlx::Connection conn(phys.toConnectionString());
    auto connRes = conn.connect();
    if (!connRes.has_value())
    {
        m_executionError = std::string(tr("sql_exec.conn_failed")) + " : " + connRes.error();
        addConsoleLog(m_executionError, LogLevel::Error);
        m_showQueryResultsPanel = true;
        m_focusQueryResultsTab = true;
        return;
    }

    addConsoleLog(std::string(tr("sql_exec.log_running")) + " : " + sqlText, LogLevel::Info);

    PGresult *res = PQexec(conn.get(), sqlText.c_str());
    ExecStatusType status = PQresultStatus(res);

    if (status == PGRES_TUPLES_OK)
    {
        int nFields = PQnfields(res);
        int nTuples = PQntuples(res);

        m_queryResultHeaders.reserve(nFields);
        for (int c = 0; c < nFields; ++c)
            m_queryResultHeaders.push_back(PQfname(res, c));

        m_queryResultRows.reserve(nTuples);
        for (int r = 0; r < nTuples; ++r)
        {
            std::vector<std::string> row;
            row.reserve(nFields);
            for (int c = 0; c < nFields; ++c)
            {
                if (PQgetisnull(res, r, c))
                    row.push_back("NULL");
                else
                    row.push_back(PQgetvalue(res, r, c));
            }
            m_queryResultRows.push_back(std::move(row));
        }

        addConsoleLog(std::string(tr("sql_exec.log_success")) + " (" + std::to_string(nTuples) + " " + tr("results.rows_returned") + ").", LogLevel::Success);
    }
    else if (status == PGRES_COMMAND_OK)
    {
        std::string affected = PQcmdTuples(res);
        std::string countStr = affected.empty() ? "0" : affected;
        m_queryResultHeaders = {tr("sql_exec.col_status"), tr("sql_exec.col_affected")};
        m_queryResultRows = {{"OK", countStr}};
        addConsoleLog(std::string(tr("sql_exec.log_cmd_success")) + " (" + countStr + " " + tr("sql_exec.rows_affected_suffix") + ").", LogLevel::Success);
    }
    else
    {
        m_executionError = PQerrorMessage(conn.get());
        addConsoleLog(std::string(tr("results.sql_error")) + " : " + m_executionError, LogLevel::Error);
    }

    PQclear(res);

    m_showQueryResultsPanel = true;
    m_focusQueryResultsTab = true;
}

// Explore récursivement les dépendances d'une SavedQuery en parcourant son graphe ou son SQL
void Application::collectCteDependenciesRecursive(
    const std::string &cteName,
    std::unordered_set<std::string> &visited,
    std::vector<CteChainStep> &outSteps,
    int currentDepth) const
{
    if (visited.contains(cteName))
        return;
    visited.insert(cteName);

    const SavedQuery *targetSq = findSavedQuery(cteName);
    if (!targetSq)
        return;

    for (const auto &candidate : m_savedQueries)
    {
        if (candidate.name == cteName)
            continue;

        size_t pos = targetSq->sql.find(candidate.name);
        while (pos != std::string::npos)
        {
            bool leftOk = (pos == 0) || (!std::isalnum(static_cast<unsigned char>(targetSq->sql[pos - 1])) && targetSq->sql[pos - 1] != '_');
            size_t endPos = pos + candidate.name.size();
            bool rightOk = (endPos >= targetSq->sql.size()) || (!std::isalnum(static_cast<unsigned char>(targetSq->sql[endPos])) && targetSq->sql[endPos] != '_');

            if (leftOk && rightOk)
            {
                collectCteDependenciesRecursive(candidate.name, visited, outSteps, currentDepth + 1);
                break;
            }
            pos = targetSq->sql.find(candidate.name, pos + 1);
        }
    }

    outSteps.push_back(CteChainStep{cteName, cteName, false, currentDepth, nullptr});
}

void Application::renderCteStackToolbar(bool hasNodes, bool hasConnection)
{
    if (!hasNodes || !hasConnection)
        ImGui::BeginDisabled();

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.18f, 0.58f, 0.30f, 0.90f));
    if (dizui::icons::button(ICON_LC_PLAY, tr("cte_stack.btn_run_pipeline"), "###RunCtePipelineBtn", ImVec2(230.0f, 28.0f)))
        executeRawSqlQuery(compileVisualGraphToSelectQuery().toSQL());
    ImGui::PopStyleColor();

    if (!hasNodes || !hasConnection)
        ImGui::EndDisabled();

    ImGui::SameLine();
    if (!hasNodes)
        ImGui::BeginDisabled();
    if (dizui::icons::button(ICON_LC_FILE_TEXT, tr("cte_stack.btn_view_sql"), "###ViewCteSqlBtn", ImVec2(185.0f, 28.0f)))
    {
        std::string fullSql = compileVisualGraphToSelectQuery().toSQL();
        std::snprintf(m_rawSqlEditorBuf.data(), m_rawSqlEditorBuf.size(), "%s", fullSql.c_str());
        addConsoleLog(tr("cte_stack.log_sql_copied"), LogLevel::Info);
    }
    if (!hasNodes)
        ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::TextDisabled("  |  %s :", tr("cte_stack.layout_label"));
    ImGui::SameLine();

    bool wasHoriz = m_cteStackHorizontal;

    if (wasHoriz)
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.52f, 0.85f, 0.90f));
    if (ImGui::Button((std::string(tr("cte_stack.layout_horizontal")) + "###CteLayoutHorizBtn").c_str(), ImVec2(105.0f, 28.0f)))
        m_cteStackHorizontal = true;
    if (wasHoriz)
        ImGui::PopStyleColor();

    ImGui::SameLine();

    if (!wasHoriz)
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.25f, 0.52f, 0.85f, 0.90f));
    if (ImGui::Button((std::string(tr("cte_stack.layout_vertical")) + "###CteLayoutVertBtn").c_str(), ImVec2(95.0f, 28.0f)))
        m_cteStackHorizontal = false;
    if (!wasHoriz)
        ImGui::PopStyleColor();
}

void Application::handleCteStackDragDrop()
{
    if (!ImGui::BeginDragDropTarget())
        return;

    auto allocateNodeId = [this]()
    {
        uintptr_t newId = 100;
        for (const auto &n : m_visualQueryNodes)
        {
            if (n.id >= newId)
                newId = n.id + 1;
        }
        return newId;
    };

    if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("DND_CTE_QUERY_NODE"))
    {
        std::string cteName(static_cast<const char *>(payload->Data));
        uintptr_t newId = allocateNodeId();
        std::string alias = "cte_" + std::to_string(newId);
        m_visualQueryNodes.push_back(VisualQueryNode{
            newId, cteName, ImVec2(150.0f, 150.0f), true, alias, {}, true});
    }
    else if (const ImGuiPayload *dsPayload = ImGui::AcceptDragDropPayload("DND_DATASET_NODE"))
    {
        std::string dsName(static_cast<const char *>(dsPayload->Data));
        uintptr_t newId = allocateNodeId();
        std::string alias = dsName;
        int suffix = 2;
        while (std::any_of(m_visualQueryNodes.begin(), m_visualQueryNodes.end(),
                           [&alias](const VisualQueryNode &n)
                           { return n.alias == alias; }))
        {
            alias = dsName + "_" + std::to_string(suffix++);
        }
        m_visualQueryNodes.push_back(VisualQueryNode{
            newId, dsName, ImVec2(150.0f, 150.0f), true, alias, {}, false});
    }

    ImGui::EndDragDropTarget();
}

std::vector<Application::CteChainStep> Application::buildCteStackPipeline() const
{
    std::vector<CteChainStep> fullPipeline;
    std::unordered_set<std::string> visitedCtes;

    for (const auto &node : m_visualQueryNodes)
    {
        if (!node.isCTE)
            continue;

        size_t beforeCount = fullPipeline.size();
        collectCteDependenciesRecursive(node.datasetName, visitedCtes, fullPipeline, 0);

        if (fullPipeline.size() > beforeCount)
        {
            fullPipeline.back().isRootNode = true;
            fullPipeline.back().alias = node.alias;
            fullPipeline.back().canvasNode = &node;
        }
    }

    for (const auto &node : m_visualQueryNodes)
    {
        if (!node.isCTE)
            fullPipeline.push_back(CteChainStep{node.datasetName, node.alias, true, 0, &node});
    }

    return fullPipeline;
}

void Application::toggleProjectionColumn(VisualQueryNode &node, size_t colIdx, const std::string &colName)
{
    std::string qualExpr = node.alias.empty() ? colName : (node.alias + "." + colName);
    std::string defAlias = node.alias.empty() ? colName : (node.alias + "_" + colName);

    if (node.selectedColumns.contains(colIdx))
    {
        node.selectedColumns.erase(colIdx);
        std::erase_if(m_projectionItems,
                      [&qualExpr](const VisualProjectionItem &p)
                      { return !p.isCustomExpression && p.sqlExpression == qualExpr; });
        return;
    }

    node.selectedColumns.insert(colIdx);
    auto it = std::find_if(m_projectionItems.begin(), m_projectionItems.end(),
                           [&qualExpr](const VisualProjectionItem &p)
                           { return !p.isCustomExpression && p.sqlExpression == qualExpr; });
    if (it == m_projectionItems.end())
    {
        uintptr_t nextId = m_projectionItems.size() + 70000;
        m_projectionItems.push_back(VisualProjectionItem{
            nextId, defAlias, qualExpr, false, false, node.id});
    }
    m_hasProjectionNode = true;
}

void Application::renderCteStackStepCard(
    int stepIdx,
    const CteChainStep &step,
    bool hasConnection,
    float cardWidth,
    float leftMargin,
    float startTopY)
{
    bool isCteStep = (step.canvasNode == nullptr || step.canvasNode->isCTE);

    if (m_cteStackHorizontal)
    {
        ImGui::SetCursorPosY(startTopY);
        if (stepIdx == 0)
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + leftMargin);
    }
    else
    {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + leftMargin);
    }

    ImVec4 borderCol = isCteStep
                           ? (step.isRootNode ? ImVec4(0.95f, 0.70f, 0.25f, 0.90f) : ImVec4(0.75f, 0.55f, 0.25f, 0.65f))
                           : ImVec4(0.30f, 0.75f, 1.0f, 0.85f);
    ImVec4 headerCol = isCteStep ? ImVec4(0.95f, 0.70f, 0.25f, 1.0f) : ImVec4(0.30f, 0.75f, 1.0f, 1.0f);

    const SavedQuery *cteRef = isCteStep ? findSavedQuery(step.queryName) : nullptr;
    size_t colCount = 0;
    if (cteRef)
        colCount = cteRef->outputSchema.size();
    else if (!isCteStep && m_activeProject && m_activeProject->datasets().contains(step.queryName))
        colCount = m_activeProject->datasets().at(step.queryName).columns().size();

    size_t visibleCols = std::min<size_t>(colCount, 14);
    float rowStep = (step.isRootNode || !isCteStep) ? 24.0f : 20.0f;
    float cardHeight = (colCount == 0) ? 85.0f : (72.0f + static_cast<float>(visibleCols) * rowStep);

    ImGui::BeginGroup();
    ImGui::PushStyleColor(ImGuiCol_Border, borderCol);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, step.isRootNode ? 1.8f : 1.2f);

    std::string cardChildId = "PipelineStepCard_" + std::to_string(stepIdx);
    ImGui::BeginChild(cardChildId.c_str(), ImVec2(cardWidth, cardHeight), true);

    std::string shortTitle = step.queryName;
    if (m_cteStackHorizontal && shortTitle.length() > 16)
        shortTitle = shortTitle.substr(0, 14) + "..";

    dizui::icons::drawIconLabel(isCteStep ? ICON_LC_FILE_TEXT : ICON_LC_DATABASE, shortTitle.c_str(), headerCol);
    if (ImGui::IsItemHovered())
        ImGui::SetItemTooltip("%s : %s", isCteStep ? "CTE" : "Table", step.queryName.c_str());

    if (isCteStep && cteRef != nullptr)
    {
        ImGui::SameLine(cardWidth - 62.0f);
        ImGui::PushID(("eye_" + std::to_string(stepIdx)).c_str());
        if (dizui::icons::smallButton(ICON_LC_EYE, "###PreviewStep"))
            m_pendingCtePreviewName = step.queryName;
        ImGui::SetItemTooltip("%s '%s'", tr("cte_stack.preview_tooltip"), step.queryName.c_str());
        ImGui::PopID();

        ImGui::SameLine();

        if (!hasConnection)
            ImGui::BeginDisabled();
        ImGui::PushID(("play_" + std::to_string(stepIdx)).c_str());
        if (dizui::icons::smallButton(ICON_LC_PLAY, "###RunStep"))
            executeRawSqlQuery(cteRef->sql);
        ImGui::SetItemTooltip("%s '%s'", tr("cte_stack.run_single_tooltip"), step.queryName.c_str());
        ImGui::PopID();
        if (!hasConnection)
            ImGui::EndDisabled();
    }

    ImGui::TextDisabled("%s : %s", tr("node.alias_label"), step.alias.c_str());
    ImGui::Separator();

    VisualQueryNode *mutableNode = const_cast<VisualQueryNode *>(step.canvasNode);

    if (isCteStep && cteRef != nullptr)
    {
        for (size_t cIdx = 0; cIdx < cteRef->outputSchema.size(); ++cIdx)
        {
            const auto &col = cteRef->outputSchema[cIdx];
            if (step.isRootNode && mutableNode != nullptr)
            {
                ImGui::PushID(static_cast<int>(cIdx));
                bool isSelected = mutableNode->selectedColumns.contains(cIdx);
                if (ImGui::Checkbox("##colChk", &isSelected))
                    toggleProjectionColumn(*mutableNode, cIdx, col.name);
                ImGui::SameLine();
                ImGui::TextUnformatted(col.name.c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetItemTooltip("%s : %s", tr("reverse.col_type"), col.dataType.c_str());
                ImGui::PopID();
            }
            else
            {
                ImGui::TextDisabled(" - %s", col.name.c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetItemTooltip("%s : %s", tr("reverse.col_type"), col.dataType.c_str());
            }
        }
    }
    else if (!isCteStep && m_activeProject && m_activeProject->datasets().contains(step.queryName))
    {
        const auto &ds = m_activeProject->datasets().at(step.queryName);
        for (const auto &[cIdx, colObj] : ds.columns())
        {
            ImGui::PushID(static_cast<int>(cIdx));
            bool isSelected = mutableNode && mutableNode->selectedColumns.contains(cIdx);
            if (mutableNode && ImGui::Checkbox("##colChkTbl", &isSelected))
                toggleProjectionColumn(*mutableNode, cIdx, colObj.name());
            ImGui::SameLine();
            ImGui::TextUnformatted(colObj.name().c_str());
            if (ImGui::IsItemHovered())
                ImGui::SetItemTooltip("Type : %s", colObj.type().c_str());
            ImGui::PopID();
        }
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::EndGroup();

    if (m_cteStackHorizontal)
    {
        ImGui::SameLine(0.0f, 8.0f);
        ImGui::SetCursorPosY(startTopY + (cardHeight * 0.5f) - 10.0f);
        dizui::icons::drawGlyph(ICON_LC_CHEVRON_RIGHT);
        ImGui::SameLine(0.0f, 8.0f);
    }
    else
    {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + leftMargin + (cardWidth * 0.5f) - 10.0f);
        dizui::icons::drawGlyph(ICON_LC_ARROW_DOWN);
    }
}

void Application::renderCteStackFinalProjectionCard(float cardWidth, float leftMargin, float startTopY)
{
    float projWidth = m_cteStackHorizontal ? 310.0f : cardWidth;
    size_t visibleProjs = std::min<size_t>(m_projectionItems.size(), 14);
    float projHeight = m_projectionItems.empty() ? 85.0f : (68.0f + static_cast<float>(visibleProjs) * 26.0f);

    if (m_cteStackHorizontal)
        ImGui::SetCursorPosY(startTopY);
    else
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + leftMargin);

    ImGui::BeginGroup();
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.35f, 0.85f, 0.45f, 0.90f));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 1.8f);
    ImGui::BeginChild("FinalProjectionCard", ImVec2(projWidth, projHeight), true);

    dizui::icons::drawIconLabel(ICON_LC_LAYERS,
        (std::string(tr("cte_stack.final_proj_header")) + " (" + std::to_string(m_projectionItems.size()) + ")").c_str(),
        ImVec4(0.35f, 0.85f, 0.45f, 1.0f));
    ImGui::Separator();

    if (m_projectionItems.empty())
    {
        ImGui::TextDisabled("%s", tr("cte_stack.final_proj_empty"));
    }
    else
    {
        int projRemoveIdx = -1;
        for (int pIdx = 0; pIdx < static_cast<int>(m_projectionItems.size()); ++pIdx)
        {
            auto &item = m_projectionItems[pIdx];
            ImGui::PushID(pIdx + 50000);
            ImGui::TextColored(ImVec4(0.35f, 0.85f, 0.45f, 1.0f), "C%d", pIdx + 1);
            ImGui::SameLine(34.0f);

            if (m_cteStackHorizontal)
            {
                std::string shortExpr = item.sqlExpression;
                if (shortExpr.length() > 16)
                    shortExpr = shortExpr.substr(0, 14) + "..";
                ImGui::TextUnformatted(shortExpr.c_str());
                if (ImGui::IsItemHovered())
                    ImGui::SetItemTooltip("%s", item.sqlExpression.c_str());
                ImGui::SameLine(155.0f);
                ImGui::SetNextItemWidth(105.0f);
            }
            else
            {
                ImGui::TextUnformatted(item.sqlExpression.c_str());
                ImGui::SameLine(320.0f);
                ImGui::TextDisabled("AS");
                ImGui::SameLine();
                ImGui::SetNextItemWidth(180.0f);
            }

            std::array<char, 128> outAliasBuf{};
            std::snprintf(outAliasBuf.data(), outAliasBuf.size(), "%s", item.alias.c_str());
            if (ImGui::InputText("##ProjOutAlias", outAliasBuf.data(), outAliasBuf.size()))
                item.alias = outAliasBuf.data();

            ImGui::SameLine(projWidth - 34.0f);
            ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
            if (dizui::icons::smallButton(ICON_LC_TRASH, "###RemoveProjection"))
                projRemoveIdx = pIdx;
            ImGui::PopStyleColor();
            ImGui::PopID();
        }

        if (projRemoveIdx >= 0)
            m_projectionItems.erase(m_projectionItems.begin() + projRemoveIdx);
    }

    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::EndGroup();

    if (m_cteStackHorizontal)
    {
        ImGui::SameLine(0.0f, 10.0f);
        ImGui::Dummy(ImVec2(8.0f, 1.0f));
    }
    else
    {
        ImGui::Spacing();
    }
}

void Application::renderCteStackEditor()
{
    ImGui::Spacing();

    bool hasNodes = !m_visualQueryNodes.empty();
    bool hasConnection = hasActiveDatabaseConnection();

    renderCteStackToolbar(hasNodes, hasConnection);
    ImGui::Separator();
    ImGui::Spacing();

    const char *scrollChildName = m_cteStackHorizontal ? "CteStackScrollRegion_H" : "CteStackScrollRegion_V";
    ImGuiWindowFlags scrollFlags = m_cteStackHorizontal ? ImGuiWindowFlags_HorizontalScrollbar : ImGuiWindowFlags_None;
    ImGui::BeginChild(scrollChildName, ImVec2(-1.0f, -1.0f), false, scrollFlags);

    handleCteStackDragDrop();

    if (m_visualQueryNodes.empty())
    {
        ImGui::Spacing();
        ImGui::TextDisabled("   %s", tr("cte_stack.empty_title"));
        ImGui::TextDisabled("   %s", tr("cte_stack.empty_hint"));
        ImGui::EndChild();
        return;
    }

    auto fullPipeline = buildCteStackPipeline();

    float availW = ImGui::GetContentRegionAvail().x;
    float cardWidth = m_cteStackHorizontal ? 245.0f : std::min(680.0f, availW - 20.0f);
    float leftMargin = m_cteStackHorizontal ? 8.0f : std::max(0.0f, (availW - cardWidth) * 0.5f);
    float startTopY = ImGui::GetCursorPosY();

    for (int stepIdx = 0; stepIdx < static_cast<int>(fullPipeline.size()); ++stepIdx)
        renderCteStackStepCard(stepIdx, fullPipeline[stepIdx], hasConnection, cardWidth, leftMargin, startTopY);

    renderCteStackFinalProjectionCard(cardWidth, leftMargin, startTopY);

    ImGui::EndChild();

    if (!m_pendingCtePreviewName.empty())
    {
        std::string target = m_pendingCtePreviewName;
        m_pendingCtePreviewName.clear();
        openCtePreviewModal(target);
    }
}
