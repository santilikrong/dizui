#include "Application.hpp"
#include <Localization.hpp>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <cppsqlx/task.hpp>
#include <cppsqlx/job.hpp>
#include <cppsqlx/workflow.hpp>
#include <cppsqlx/logger.hpp>
#include <imgui_node_editor.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cstdio>
#include <thread>
#include <chrono>
#include <stdexcept>

namespace ed = ax::NodeEditor;

namespace
{
    std::vector<std::string> workflowForEachValues(const char *text)
    {
        std::vector<std::string> values;
        std::string input(text);
        size_t start = 0;
        while (start < input.size())
        {
            const size_t end = input.find('\n', start);
            std::string value = input.substr(start, end == std::string::npos ? std::string::npos : end - start);
            if (!value.empty() && value.back() == '\r')
                value.pop_back();
            if (!value.empty())
                values.push_back(std::move(value));
            if (end == std::string::npos)
                break;
            start = end + 1;
        }
        return values;
    }

    bool workflowForEachInputIsValid(bool enabled, const char *variable, const char *valuesText)
    {
        if (!enabled)
            return true;
        const auto values = workflowForEachValues(valuesText);
        return variable[0] != '\0' && values.size() <= 1000;
    }
}

void Application::renderWorkflowEditor()
{
    renderWorkflowToolbar();
    ImGui::BeginChild("WorkflowForEachSettings", ImVec2(-1.0f, m_workflowForEachEnabled ? 126.0f : 34.0f), false);
    ImGui::Checkbox(tr("wf_foreach.enabled"), &m_workflowForEachEnabled);
    if (m_workflowForEachEnabled)
    {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(220.0f);
        ImGui::InputText(tr("wf_foreach.variable"), m_workflowForEachVariableBuf, IM_ARRAYSIZE(m_workflowForEachVariableBuf));
        ImGui::SameLine();
        ImGui::TextDisabled("%s", tr("wf_foreach.values_hint"));
        ImGui::InputTextMultiline("##WorkflowForEachValues", m_workflowForEachValuesBuf, IM_ARRAYSIZE(m_workflowForEachValuesBuf), ImVec2(-1.0f, 72.0f));
        const auto values = workflowForEachValues(m_workflowForEachValuesBuf);
        if (m_workflowForEachVariableBuf[0] == '\0')
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.3f, 1.0f), "%s", tr("wf_foreach.variable_required"));
        else if (values.size() > 1000)
            ImGui::TextColored(ImVec4(1.0f, 0.35f, 0.3f, 1.0f), "%s", tr("wf_foreach.too_many_values"));
        else
            ImGui::TextDisabled("%s: %zu", tr("wf_foreach.value_count"), values.size());
    }
    ImGui::EndChild();
    ImGui::Separator();
    renderWorkflowCanvas();
    renderWorkflowModals();
}

void Application::renderWorkflowToolbar()
{
    ImGui::BeginChild("WorkflowHeaderBandeau", ImVec2(-1.0f, 45.0f), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    ImGui::SetCursorPosY((45.0f - ImGui::GetTextLineHeight()) * 0.5f);
    dizui::icons::drawDisabledIconLabel(ICON_LC_ACTIVITY, tr("wf_toolbar.label"));

    ImGui::SameLine();
    ImGui::SetCursorPosY((45.0f - ImGui::GetFrameHeight()) * 0.5f);
    ImGui::SetNextItemWidth(220.0f);
    ImGui::InputText("##ActiveWorkflowNameInput", m_activeWorkflowNameBuf, IM_ARRAYSIZE(m_activeWorkflowNameBuf));

    float actions_zone_width = (32.0f * 5) + 32.0f;
    float actions_x = ImGui::GetWindowWidth() - actions_zone_width;
    float target_buttons_y = (45.0f - 28.0f) * 0.5f;

    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.40f, 0.40f, 0.40f, 0.35f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.50f, 0.50f, 0.50f, 0.55f));
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 1.0f, 1.0f, 0.85f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 4.0f);

    // BOUTON 0 : Recentrer la vue
    ImGui::SetCursorPosX(actions_x);
    ImGui::SetCursorPosY(target_buttons_y);
    if (dizui::icons::button(ICON_LC_MAXIMIZE_2, "", "###WorkflowRecenter", ImVec2(32.0f, 28.0f)))
    {
        ed::SetCurrentEditor(m_workflowContext);
        ed::NavigateToContent();
        ed::SetCurrentEditor(nullptr);
    }
    ImGui::SetItemTooltip("%s", tr("wf_toolbar.recenter_tooltip"));

    // BOUTON 1 : Visualiser le JSON
    ImGui::SameLine();
    ImGui::SetCursorPosY(target_buttons_y);
    if (dizui::icons::button(ICON_LC_SEARCH, "", "###WorkflowPreview", ImVec2(32.0f, 28.0f)))
    {
        if (workflowForEachInputIsValid(m_workflowForEachEnabled, m_workflowForEachVariableBuf, m_workflowForEachValuesBuf))
            m_compiledWorkflowJson = compileWorkflowToJSON(std::string(m_activeWorkflowNameBuf));
        else
            m_compiledWorkflowJson = tr("wf_foreach.invalid_settings");
        m_showWorkflowJsonModal = true;
    }
    ImGui::SetItemTooltip("%s", tr("wf_toolbar.view_json_tooltip"));

    // BOUTON 2 : Ajouter au Projet
    ImGui::SameLine();
    ImGui::SetCursorPosY(target_buttons_y);
    if (dizui::icons::button(ICON_LC_PLUS_CIRCLE, "", "###WorkflowSave", ImVec2(32.0f, 28.0f)))
    {
        strncpy(m_saveWorkflowNameBuf, m_activeWorkflowNameBuf, sizeof(m_saveWorkflowNameBuf) - 1);
        strncpy(m_saveWorkflowDescBuf, m_activeWorkflowDescBuf, sizeof(m_saveWorkflowDescBuf) - 1);
        m_showSaveWorkflowModal = true;
    }
    ImGui::SetItemTooltip("%s", tr("wf_toolbar.save_tooltip"));

    // BOUTON 3 : Effacer le canevas
    ImGui::SameLine();
    ImGui::SetCursorPosY(target_buttons_y);
    if (dizui::icons::button(ICON_LC_TRASH, "", "###WorkflowClear", ImVec2(32.0f, 28.0f)))
    {
        const bool hasCanvasState = !m_workflowNodes.empty() || !m_workflowLinks.empty();
        auto historyBefore = hasCanvasState ? std::optional<ProjectHistorySnapshot>(captureProjectHistorySnapshot()) : std::nullopt;
        m_workflowNodes.clear();
        m_workflowLinks.clear();
        std::lock_guard<std::mutex> lock(m_workflowStatusMutex);
        m_liveJobStatuses.clear();
        m_liveJobMessages.clear();
        if (historyBefore)
            recordProjectHistoryAction(tr("history.clear_workflow_canvas"), std::move(*historyBefore));
    }
    ImGui::SetItemTooltip("%s", tr("wf_toolbar.clear_tooltip"));

    // BOUTON 4 : Exécuter le workflow
    ImGui::SameLine();
    ImGui::SetCursorPosY(target_buttons_y);
    bool isRunning = m_isWorkflowRunning.load();
    const bool loopSettingsValid = workflowForEachInputIsValid(m_workflowForEachEnabled, m_workflowForEachVariableBuf, m_workflowForEachValuesBuf);
    if (isRunning || !loopSettingsValid)
        ImGui::BeginDisabled();

    if (dizui::icons::button(ICON_LC_PLAY, "", "###WorkflowRun", ImVec2(32.0f, 28.0f)))
    {
        if (!m_workflowNodes.empty())
        {
            m_showRunWorkflowModal = true;
        }
    }
    if (isRunning || !loopSettingsValid)
        ImGui::EndDisabled();
    ImGui::SetItemTooltip("%s", isRunning ? tr("wf_toolbar.running_tooltip") : (!loopSettingsValid ? tr("wf_foreach.invalid_settings") : tr("wf_toolbar.run_tooltip")));

    ImGui::PopStyleVar(1);
    ImGui::PopStyleColor(4);
    ImGui::EndChild();
}

void Application::renderWorkflowCanvas()
{
    ImGui::BeginChild("WorkflowNodeCanvasZone", ImVec2(-1.0f, -1.0f), false, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoMove);

    ed::SetCurrentEditor(m_workflowContext);
    ed::Begin("WorkflowCanvas");

    ed::GetStyle().LinkStrength = 130.0f;
    ed::GetStyle().PinRadius = 5.0f;
    ed::GetStyle().PivotAlignment = ImVec2(0.0f, 0.5f);
    ed::GetStyle().SourceDirection = ImVec2(1.0f, 0.0f);
    ed::GetStyle().TargetDirection = ImVec2(-1.0f, 0.0f);
    ed::GetStyle().PinArrowSize = 0.0f;

    // 1. Gestion du Drag & Drop asynchrone
    static std::string pending_task_name = "";
    static ImVec2 pending_mouse_pos;
    static bool has_pending_drop = false;

    if (has_pending_drop)
    {
        has_pending_drop = false;
        auto historyBefore = captureProjectHistorySnapshot();
        ImVec2 canvas_pos = ed::ScreenToCanvas(pending_mouse_pos);

        uintptr_t maxNodeId = 2000;
        for (const auto &existing : m_workflowNodes)
        {
            if (existing.id >= maxNodeId)
                maxNodeId = existing.id + 1;
        }

        m_workflowNodes.push_back(WorkflowJobNode{
            maxNodeId,
            pending_task_name,
            canvas_pos,
            true,
            maxNodeId * 10,
            (maxNodeId * 10) + 1});
        recordProjectHistoryAction(tr("history.add_workflow_node"), std::move(historyBefore));
    }

    // 2. Synchronisation thread-safe des statuts d'exécution
    {
        std::lock_guard<std::mutex> lock(m_workflowStatusMutex);
        for (auto &n : m_workflowNodes)
        {
            if (m_liveJobStatuses.contains(n.taskName))
                n.executionStatus = m_liveJobStatuses[n.taskName];
            if (m_liveJobMessages.contains(n.taskName))
                n.statusMessage = m_liveJobMessages[n.taskName];
        }
    }

    // Stocke le pourcentage lissé par nœud pour une animation fluide entre les étapes SQL
    static std::unordered_map<uintptr_t, float> s_smoothedPercent;

    // 3. Rendu des nœuds de jobs
    for (auto &node : m_workflowNodes)
    {
        if (node.needsPositionInitialization)
        {
            node.needsPositionInitialization = false;
            ed::SetNodePosition(node.id, node.position);
        }

        // Lecture thread-safe AVANT la définition des couleurs du nœud
        VisualJobStatus currentJobStatus = node.executionStatus;
        std::string liveMsg = node.statusMessage;
        int stepCur = 0;
        int stepTot = 0;
        {
            std::lock_guard<std::mutex> lock(m_workflowStatusMutex);
            if (m_liveJobStatuses.contains(node.taskName))
                currentJobStatus = m_liveJobStatuses[node.taskName];
            if (m_liveJobMessages.contains(node.taskName))
                liveMsg = m_liveJobMessages[node.taskName];
            stepCur = node.currentStep;
            stepTot = node.totalSteps;
        }
        node.executionStatus = currentJobStatus;
        node.statusMessage = liveMsg;

        ImVec4 nodeBgColor = ImVec4(0.11f, 0.16f, 0.25f, 0.95f);
        ImVec4 borderColor = ImVec4(0.25f, 0.45f, 0.75f, 1.0f);
        ImVec4 statusTextColor = ImVec4(0.45f, 0.70f, 1.0f, 1.0f);
        const char *statusTag = tr("wf_node.status_idle");

        if (currentJobStatus == VisualJobStatus::Running)
        {
            nodeBgColor = ImVec4(0.22f, 0.12f, 0.32f, 0.95f);
            borderColor = ImVec4(0.65f, 0.30f, 0.95f, 1.0f);
            statusTextColor = ImVec4(0.80f, 0.50f, 1.0f, 1.0f);
            statusTag = tr("wf_node.status_running");
        }
        else if (currentJobStatus == VisualJobStatus::Success)
        {
            nodeBgColor = ImVec4(0.10f, 0.24f, 0.16f, 0.95f);
            borderColor = ImVec4(0.20f, 0.80f, 0.40f, 1.0f);
            statusTextColor = ImVec4(0.30f, 0.90f, 0.50f, 1.0f);
            statusTag = tr("wf_node.status_success");
        }
        else if (currentJobStatus == VisualJobStatus::Failed)
        {
            nodeBgColor = ImVec4(0.28f, 0.10f, 0.12f, 0.95f);
            borderColor = ImVec4(0.90f, 0.25f, 0.25f, 1.0f);
            statusTextColor = ImVec4(0.95f, 0.40f, 0.40f, 1.0f);
            statusTag = tr("wf_node.status_failed");
        }

        ed::PushStyleColor(ed::StyleColor_NodeBg, nodeBgColor);
        ed::PushStyleColor(ed::StyleColor_NodeBorder, borderColor);
        ed::PushStyleVar(ed::StyleVar_NodePadding, ImVec4(0.0f, 10.0f, 0.0f, 10.0f));
        ed::PushStyleVar(ed::StyleVar_NodeRounding, 6.0f);

        ed::BeginNode(node.id);
        ImGui::BeginGroup();

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12.0f);
        dizui::icons::drawIconLabel(ICON_LC_ACTIVITY, statusTag, statusTextColor);

        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12.0f);
        ImGui::TextColored(ImVec4(1.0f, 1.0f, 1.0f, 0.85f), "%s", node.taskName.c_str());

        // Calcul du pourcentage lissé (sans saut brutal entre 0% et 100%)
        float &smoothedPct = s_smoothedPercent[node.id];
        if (currentJobStatus == VisualJobStatus::Idle)
        {
            smoothedPct = 0.0f;
        }
        else if (currentJobStatus == VisualJobStatus::Success)
        {
            smoothedPct = 100.0f;
        }
        else if (currentJobStatus == VisualJobStatus::Running && stepTot > 0)
        {
            float basePct = (static_cast<float>(stepCur) / static_cast<float>(stepTot)) * 100.0f;
            float nextStepCap = (static_cast<float>(std::min(stepCur + 1, stepTot)) / static_cast<float>(stepTot)) * 100.0f - 2.0f;
            if (nextStepCap < basePct)
                nextStepCap = basePct;

            if (smoothedPct < basePct)
                smoothedPct = basePct;
            else if (smoothedPct < nextStepCap)
                smoothedPct = std::min(nextStepCap, smoothedPct + ImGui::GetIO().DeltaTime * 12.0f);
        }

        // Affichage épuré sans fond de l'avancement en nombre d'étapes et pourcentage
        if (stepTot > 0 && (currentJobStatus == VisualJobStatus::Running ||
                            currentJobStatus == VisualJobStatus::Success ||
                            currentJobStatus == VisualJobStatus::Failed))
        {
            int percent = static_cast<int>(std::clamp(smoothedPct, 0.0f, 100.0f));

            ImVec4 progressColor = ImVec4(0.35f, 0.85f, 0.50f, 1.0f);
            const char *stepIcon = ICON_LC_CHECK;

            if (currentJobStatus == VisualJobStatus::Running)
            {
                progressColor = ImVec4(0.95f, 0.72f, 0.25f, 1.0f);
                stepIcon = ICON_LC_LOADER;
            }
            else if (currentJobStatus == VisualJobStatus::Failed)
            {
                progressColor = ImVec4(0.95f, 0.35f, 0.35f, 1.0f);
                stepIcon = ICON_LC_X;
            }

            ImGui::Spacing();
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 12.0f);
            dizui::icons::drawIconLabel(stepIcon,
                                        (std::to_string(stepCur) + " / " + std::to_string(stepTot) + " (" + std::to_string(percent) + "%)").c_str(),
                                        progressColor);
        }

        ImGui::Spacing();
        ImGui::Dummy(ImVec2(0.0f, 4.0f));

        if (ImGui::BeginTable("##WorkflowPinsTable", 2, ImGuiTableFlags_None, ImVec2(160.0f, 0.0f)))
        {
            ImGui::TableSetupColumn("InCol", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableSetupColumn("OutCol", ImGuiTableColumnFlags_WidthStretch, 0.5f);
            ImGui::TableNextRow();

            ImGui::TableSetColumnIndex(0);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() - 4.0f);
            ed::PushStyleVar(ed::StyleVar_TargetDirection, ImVec2(-1.0f, 0.0f));
            ed::PushStyleVar(ed::StyleVar_PinArrowSize, 10.0f);
            ed::PushStyleVar(ed::StyleVar_PinArrowWidth, 6.0f);

            ed::BeginPin(node.inputPinId, ed::PinKind::Input);
            ImVec2 pos = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(8.0f, 8.0f));
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(pos.x + 4.0f, pos.y + 4.0f), 3.5f, ImGui::ColorConvertFloat4ToU32(ImVec4(0.35f, 0.65f, 0.95f, 0.9f)));
            ed::EndPin();
            ed::PopStyleVar(3);

            ImGui::TableSetColumnIndex(1);
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 4.0f);
            ed::PushStyleVar(ed::StyleVar_SourceDirection, ImVec2(1.0f, 0.0f));
            ed::PushStyleVar(ed::StyleVar_PinArrowSize, 0.0f);

            ed::BeginPin(node.outputPinId, ed::PinKind::Output);
            ImVec2 pos_out = ImGui::GetCursorScreenPos();
            ImGui::Dummy(ImVec2(8.0f, 8.0f));
            ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(pos_out.x + 4.0f, pos_out.y + 4.0f), 3.5f, ImGui::ColorConvertFloat4ToU32(ImVec4(0.35f, 0.65f, 0.95f, 0.9f)));
            ed::EndPin();
            ed::PopStyleVar(2);

            ImGui::EndTable();
        }

        ImGui::EndGroup();
        ed::EndNode();

        ed::PopStyleVar(2);
        ed::PopStyleColor(2);

        if (ImGui::IsItemHovered() && !node.statusMessage.empty())
        {
            ImGui::SetItemTooltip("%s : %s", tr("sql_exec.col_status"), node.statusMessage.c_str());
        }
    }

    // 4. Rendu des liens de dépendances
    for (const auto &link : m_workflowLinks)
    {
        ed::Link(link.id, link.startPinId, link.endPinId, ImVec4(0.90f, 0.90f, 0.90f, 0.85f), 2.0f);
    }

    // 5. Création et suppression de liens / nœuds
    if (ed::BeginCreate())
    {
        ed::PinId startPin, endPin;
        if (ed::QueryNewLink(&startPin, &endPin))
        {
            if (ed::AcceptNewItem(ImVec4(0.4f, 0.8f, 1.0f, 1.0f), 2.5f))
            {
                auto historyBefore = captureProjectHistorySnapshot();
                uintptr_t maxLinkId = 5000;
                for (const auto &existingLink : m_workflowLinks)
                {
                    if (existingLink.id >= maxLinkId)
                        maxLinkId = existingLink.id + 1;
                }
                m_workflowLinks.push_back(WorkflowJobLink{maxLinkId, startPin.Get(), endPin.Get()});
                recordProjectHistoryAction(tr("history.connect_workflow_nodes"), std::move(historyBefore));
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
                std::erase_if(m_workflowNodes, [deletedNodeId](const WorkflowJobNode &n)
                              { return n.id == deletedNodeId.Get(); });
                std::erase_if(m_workflowLinks, [deletedNodeId](const WorkflowJobLink &l)
                              { return (l.startPinId / 10 == deletedNodeId.Get()) || (l.endPinId / 10 == deletedNodeId.Get()); });
                recordProjectHistoryAction(tr("history.delete_workflow_node"), std::move(historyBefore));
            }
        }
    }
    ed::EndDelete();
    if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ed::GetHoveredNode().Get() != 0)
        m_pendingWorkflowMoveHistory = captureProjectHistorySnapshot();
    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left) && m_pendingWorkflowMoveHistory)
    {
        ProjectHistorySnapshot before = std::move(*m_pendingWorkflowMoveHistory);
        m_pendingWorkflowMoveHistory.reset();
        const ProjectHistorySnapshot after = captureProjectHistorySnapshot();
        if (before.activeWorkflowState != after.activeWorkflowState)
            recordProjectHistoryAction(tr("history.move_workflow_node"), std::move(before));
    }
    if (m_needsWorkflowCentering && !m_workflowNodes.empty())
    {
        ed::NavigateToContent(0.0f);
        m_needsWorkflowCentering = false;
    }
    ed::End();
    ed::SetCurrentEditor(nullptr);
    if (ImGui::BeginDragDropTarget())
    {
        if (const ImGuiPayload *payload = ImGui::AcceptDragDropPayload("DND_WORKFLOW_TASK_NODE"))
        {
            pending_task_name = (const char *)payload->Data;
            pending_mouse_pos = ImGui::GetMousePos();
            has_pending_drop = true;
        }
        ImGui::EndDragDropTarget();
    }
    ImGui::EndChild();
}

void Application::renderWorkflowModals()
{
    // MODALE 1 : APERÇU DU JSON DU WORKFLOW
    // MODALE 1 : APERÇU JSON DU WORKFLOW
    std::string wfJsonModalTitle = std::string(tr("wf_modal.json_title")) + "###WorkflowJsonModal";
    if (m_showWorkflowJsonModal)
        ImGui::OpenPopup(wfJsonModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(800.0f, 550.0f), ImGuiCond_Once);
    ImGui::SetNextWindowSizeConstraints(ImVec2(450.0f, 250.0f), ImVec2(1600.0f, 900.0f));
    if (ImGui::BeginPopupModal(wfJsonModalTitle.c_str(), &m_showWorkflowJsonModal, ImGuiWindowFlags_None))
    {
        dizui::icons::drawIconLabel(ICON_LC_BOX, tr("wf_modal.json_subtitle"), ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
        ImGui::Separator();
        ImGui::Spacing();

        float text_area_height = ImGui::GetContentRegionAvail().y - 45.0f;
        ImGui::InputTextMultiline("##WorkflowJsonPreviewArea",
                                  const_cast<char *>(m_compiledWorkflowJson.c_str()), m_compiledWorkflowJson.length() + 1,
                                  ImVec2(-1.0f, text_area_height), ImGuiInputTextFlags_ReadOnly);

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        float avail_x = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + avail_x - 120.0f);
        if (ImGui::Button(tr("btn.close"), ImVec2(120.0f, 0.0f)))
        {
            m_showWorkflowJsonModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }

    // MODALE 2 : ENREGISTREMENT DU WORKFLOW DANS LE PROJET
    std::string saveWfModalTitle = std::string(tr("wf_modal.save_title")) + "###SaveWorkflowModal";
    if (m_showSaveWorkflowModal)
        ImGui::OpenPopup(saveWfModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(460.0f, 240.0f), ImGuiCond_Once);
    if (ImGui::BeginPopupModal(saveWfModalTitle.c_str(), &m_showSaveWorkflowModal, ImGuiWindowFlags_NoResize))
    {
        dizui::icons::drawIconLabel(ICON_LC_FOLDER_OPEN, tr("wf_modal.save_subtitle"), ImVec4(0.3f, 0.75f, 1.0f, 1.0f));
        ImGui::Separator();
        ImGui::Spacing();

        ImGui::Text("%s", tr("wf_modal.name_label"));
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputText("##WorkflowNameInput", m_saveWorkflowNameBuf, IM_ARRAYSIZE(m_saveWorkflowNameBuf));

        ImGui::Spacing();
        ImGui::Text("%s", tr("wf_modal.desc_label"));
        ImGui::SetNextItemWidth(-1.0f);
        ImGui::InputTextMultiline("##WorkflowDescInput", m_saveWorkflowDescBuf, IM_ARRAYSIZE(m_saveWorkflowDescBuf), ImVec2(-1.0f, 60.0f));

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        float avail_x = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(avail_x - 230.0f);
        if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
        {
            m_showSaveWorkflowModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        const bool loopSettingsValid = workflowForEachInputIsValid(m_workflowForEachEnabled, m_workflowForEachVariableBuf, m_workflowForEachValuesBuf);
        if (!loopSettingsValid)
            ImGui::BeginDisabled();
        if (ImGui::Button(tr("btn.save"), ImVec2(120.0f, 0.0f)))
        {
            if (strlen(m_saveWorkflowNameBuf) > 0)
            {
                auto historyBefore = captureProjectHistorySnapshot();
                strncpy(m_activeWorkflowNameBuf, m_saveWorkflowNameBuf, sizeof(m_activeWorkflowNameBuf) - 1);
                m_activeWorkflowNameBuf[sizeof(m_activeWorkflowNameBuf) - 1] = '\0';
                strncpy(m_activeWorkflowDescBuf, m_saveWorkflowDescBuf, sizeof(m_activeWorkflowDescBuf) - 1);
                m_activeWorkflowDescBuf[sizeof(m_activeWorkflowDescBuf) - 1] = '\0';
                std::string wfName(m_saveWorkflowNameBuf);
                std::string wfDesc(m_saveWorkflowDescBuf);
                std::string wfJson = compileWorkflowToJSON(wfName);

                nlohmann::json wfVisualState;
                wfVisualState["nodes"] = nlohmann::json::array();
                ed::SetCurrentEditor(m_workflowContext);
                for (const auto &n : m_workflowNodes)
                {
                    ImVec2 pos = ed::GetNodePosition(n.id);
                    wfVisualState["nodes"].push_back({{"id", n.id},
                                                      {"taskName", n.taskName},
                                                      {"x", pos.x},
                                                      {"y", pos.y},
                                                      {"inputPinId", n.inputPinId},
                                                      {"outputPinId", n.outputPinId}});
                }
                ed::SetCurrentEditor(nullptr);

                wfVisualState["links"] = nlohmann::json::array();
                for (const auto &l : m_workflowLinks)
                {
                    wfVisualState["links"].push_back({{"id", l.id},
                                                      {"startPinId", l.startPinId},
                                                      {"endPinId", l.endPinId}});
                }

                SavedWorkflow updatedWf{wfName, wfDesc, wfJson, wfVisualState};
                auto it = std::find_if(m_savedWorkflows.begin(), m_savedWorkflows.end(),
                                       [&wfName](const SavedWorkflow &w)
                                       { return w.name == wfName; });
                if (it != m_savedWorkflows.end())
                    *it = std::move(updatedWf);
                else
                    m_savedWorkflows.push_back(std::move(updatedWf));
                recordProjectHistoryAction(tr("history.save_workflow"), std::move(historyBefore));

                m_showSaveWorkflowModal = false;
                ImGui::CloseCurrentPopup();
            }
        }
        if (!loopSettingsValid)
            ImGui::EndDisabled();
        ImGui::EndPopup();
    }
    // MODALE 3 : PARAMÈTRES D'EXÉCUTION DU WORKFLOW
    std::string runWfModalTitle = std::string(tr("wf_modal.run_title")) + "###RunWorkflowModal";
    if (m_showRunWorkflowModal)
        ImGui::OpenPopup(runWfModalTitle.c_str());

    ImGui::SetNextWindowSize(ImVec2(450.0f, 230.0f), ImGuiCond_Once);
    if (ImGui::BeginPopupModal(runWfModalTitle.c_str(), &m_showRunWorkflowModal, ImGuiWindowFlags_NoResize))
    {
        dizui::icons::drawIconLabel(ICON_LC_PLAY, tr("wf_modal.run_subtitle"), ImVec4(0.3f, 0.85f, 0.45f, 1.0f));
        ImGui::Separator();
        ImGui::Spacing();

        std::vector<std::string> gatewayNames;

        if (m_activeProject)
        {
            for (const auto &[gwName, gwObj] : m_activeProject->logicalConnections())
            {
                if (!gwName.empty())
                    gatewayNames.push_back(gwName);
            }
        }
        ImGui::Text("%s", tr("wf_modal.gateway_label"));
        ImGui::SetNextItemWidth(-1.0f);
        if (gatewayNames.empty())
        {
            ImGui::TextColored(ImVec4(0.95f, 0.4f, 0.4f, 1.0f), "%s", tr("wf_modal.no_gateway_error"));
        }
        else
        {
            if (m_selectedRunGatewayIndex >= static_cast<int>(gatewayNames.size()))
                m_selectedRunGatewayIndex = 0;

            if (ImGui::BeginCombo("##RunGatewayCombo", gatewayNames[m_selectedRunGatewayIndex].c_str()))
            {
                for (int i = 0; i < static_cast<int>(gatewayNames.size()); ++i)
                {
                    if (ImGui::Selectable(gatewayNames[i].c_str(), m_selectedRunGatewayIndex == i))
                        m_selectedRunGatewayIndex = i;
                }
                ImGui::EndCombo();
            }
        }
        ImGui::Spacing();
        const char *envContexts[] = {"DEV", "TEST", "PROD"};
        ImGui::Text("%s", tr("wf_modal.target_env_label"));
        ImGui::SetNextItemWidth(-1.0f);
        if (ImGui::BeginCombo("##RunEnvContextCombo", envContexts[m_selectedRunContextIndex]))
        {
            for (int i = 0; i < 3; ++i)
            {
                if (ImGui::Selectable(envContexts[i], m_selectedRunContextIndex == i))
                    m_selectedRunContextIndex = i;
            }
            ImGui::EndCombo();
        }
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        float avail_x = ImGui::GetContentRegionAvail().x;
        ImGui::SetCursorPosX(avail_x - 230.0f);
        if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
        {
            m_showRunWorkflowModal = false;
            ImGui::CloseCurrentPopup();
        }
        ImGui::SameLine();
        bool canLaunch = !gatewayNames.empty();
        if (!canLaunch)
            ImGui::BeginDisabled();
        if (ImGui::Button(tr("wf_modal.btn_launch"), ImVec2(120.0f, 0.0f)))
        {
            launchWorkflowExecutionAsync(
                gatewayNames[m_selectedRunGatewayIndex],
                envContexts[m_selectedRunContextIndex]);
            m_showRunWorkflowModal = false;
            ImGui::CloseCurrentPopup();
        }
        if (!canLaunch)
            ImGui::EndDisabled();
        ImGui::EndPopup();
    }
}

std::string Application::compileWorkflowToJSON(const std::string &workflowName)
{
    // Priorité au paramètre passé, sinon lecture du champ actif de l'interface
    std::string effectiveName = workflowName.empty() ? std::string(m_activeWorkflowNameBuf) : workflowName;
    if (effectiveName.empty())
        effectiveName = "Workflow_Sans_Nom";

    cppsqlx::Workflow workflow(effectiveName);

    cppsqlx::ConnectionContext ctx;
    ctx.name_ = effectiveName;
    ctx.description_ = std::string(m_activeWorkflowDescBuf);
    workflow.setContext(std::move(ctx));

    if (m_workflowForEachEnabled)
    {
        auto values = workflowForEachValues(m_workflowForEachValuesBuf);
        auto loopResult = workflow.setForEach(m_workflowForEachVariableBuf, std::move(values));
        if (!loopResult)
            throw std::runtime_error(loopResult.error());
    }

    std::map<uintptr_t, std::shared_ptr<cppsqlx::Job>> nodeIdToJobMap;

    // 1. Création des Jobs avec leurs coordonnées et leur Task associée
    for (const auto &node : m_workflowNodes)
    {
        auto job = std::make_shared<cppsqlx::Job>(node.taskName);

        ed::SetCurrentEditor(m_workflowContext);
        ImVec2 pos = ed::GetNodePosition(node.id);
        ed::SetCurrentEditor(nullptr);

        job->setX(static_cast<int>(pos.x));
        job->setY(static_cast<int>(pos.y));

        for (const auto &savedTask : m_savedTasks)
        {
            if (savedTask.name() == node.taskName)
            {
                job->addTask(1, std::make_shared<cppsqlx::Task>(savedTask));
                break;
            }
        }

        nodeIdToJobMap[node.id] = job;
        workflow.addJob(job);
    }

    // 2. Conversion des câbles en Conditions de dépendance
    for (const auto &link : m_workflowLinks)
    {
        uintptr_t srcNodeId = link.startPinId / 10;
        uintptr_t dstNodeId = link.endPinId / 10;

        if (nodeIdToJobMap.contains(srcNodeId) && nodeIdToJobMap.contains(dstNodeId))
        {
            auto parentJob = nodeIdToJobMap[srcNodeId];
            auto childJob = nodeIdToJobMap[dstNodeId];

            cppsqlx::Condition depCondition(parentJob->name(), cppsqlx::JobStatus::Success);
            childJob->addCondition(std::move(depCondition));
        }
    }

    return workflow.toJSON().dump(4);
}

void Application::launchWorkflowExecutionAsync(const std::string &logicalConnName, const std::string &envContext)
{
    if (m_isWorkflowRunning.load() || !m_activeProject)
        return;

    if (!workflowForEachInputIsValid(m_workflowForEachEnabled, m_workflowForEachVariableBuf, m_workflowForEachValuesBuf))
    {
        addConsoleLog(tr("wf_foreach.invalid_settings"), LogLevel::Error);
        return;
    }

    // 1. Récupération et assainissement de la passerelle logique
    auto &gateways = m_activeProject->logicalConnections();
    auto it = gateways.find(logicalConnName);
    if (it == gateways.end())
    {
        std::string errMsg = std::string(tr("wf_exec.gateway_not_found")) + " : '" + logicalConnName + "'";
        std::cerr << "[dizui] " << errMsg << std::endl;
        addConsoleLog(errMsg, LogLevel::Error);
        return;
    }

    if (it->second.name().empty())
    {
        it->second.setName(logicalConnName);
    }

    // 2. Vérification de la présence d'une configuration physique pour l'environnement cible (DEV/TEST/PROD)
    auto configCheck = it->second.getConfiguration(envContext);
    if (!configCheck.has_value())
    {
        std::string errMsg = std::string(tr("wf_exec.launch_failed")) + " : " + configCheck.error();
        std::cerr << "[dizui] " << errMsg << std::endl;
        addConsoleLog(errMsg, LogLevel::Error);
        return;
    }

    // 3. Compilation et validation du Workflow
    std::string wfName(m_activeWorkflowNameBuf);
    std::string wfJsonStr = compileWorkflowToJSON(wfName);
    auto wfRes = cppsqlx::Workflow::fromJSON(nlohmann::json::parse(wfJsonStr));

    if (!wfRes.has_value())
    {
        std::string errMsg = std::string(tr("wf_exec.init_failed")) + " : " + wfRes.error();
        std::cerr << "[dizui] " << errMsg << std::endl;
        addConsoleLog(errMsg, LogLevel::Error);
        return;
    }

    // 4. Initialisation de tous les jobs en statut "En attente" et calcul fiable du total d'étapes
    {
        std::lock_guard<std::mutex> lock(m_workflowStatusMutex);
        m_liveJobStatuses.clear();
        m_liveJobMessages.clear();

        const auto &projectTasks = m_activeProject->tasks();
        for (auto &node : m_workflowNodes)
        {
            m_liveJobStatuses[node.taskName] = VisualJobStatus::Idle;
            m_liveJobMessages[node.taskName] = tr("wf_node.msg_pending");

            node.currentStep = 0;
            node.totalSteps = 0;

            // Recherche prioritaire dans m_savedTasks (source UI la plus récente), sinon dans m_activeProject
            auto savedIt = std::find_if(m_savedTasks.begin(), m_savedTasks.end(),
                                        [&node](const cppsqlx::Task &t)
                                        { return t.name() == node.taskName; });
            if (savedIt != m_savedTasks.end())
            {
                node.totalSteps = static_cast<int>(savedIt->steps().size());
            }
            else if (auto taskIt = projectTasks.find(node.taskName); taskIt != projectTasks.end())
            {
                node.totalSteps = static_cast<int>(taskIt->second.steps().size());
            }
        }
    }

    m_isWorkflowRunning.store(true);
    auto workflowPtr = std::make_shared<cppsqlx::Workflow>(std::move(wfRes.value()));

    m_activeProject->resolveDependencies();
    cppsqlx::LogicalConnection targetGateway = m_activeProject->logicalConnections().at(logicalConnName);

    std::thread([this, workflowPtr, targetGateway, envContext]()
                {
        try
        {
            workflowPtr->run(targetGateway, envContext, [this](const std::string& jobName, cppsqlx::JobStatus status, const std::string& msg) {
                std::lock_guard<std::mutex> lock(m_workflowStatusMutex);
                m_liveJobMessages[jobName] = msg;

                VisualJobStatus visualStatus = VisualJobStatus::Idle;
                if (status == cppsqlx::JobStatus::Running)
                    visualStatus = VisualJobStatus::Running;
                else if (status == cppsqlx::JobStatus::Success)
                    visualStatus = VisualJobStatus::Success;
                else if (status == cppsqlx::JobStatus::Failed)
                    visualStatus = VisualJobStatus::Failed;

                m_liveJobStatuses[jobName] = visualStatus;

                // Mise à jour de l'avancement des étapes sur les nœuds correspondants
                for (auto &node : m_workflowNodes)
                {
                    if (node.taskName != jobName && jobName.find(node.taskName) == std::string::npos)
                        continue;

                    // Synchronise aussi la clé exacte du nœud si le jobName du moteur était préfixé
                    m_liveJobStatuses[node.taskName] = visualStatus;
                    m_liveJobMessages[node.taskName] = msg;

                    if (status == cppsqlx::JobStatus::Success)
                    {
                        if (node.totalSteps <= 0)
                            node.totalSteps = 1;
                        node.currentStep = node.totalSteps;
                    }
                    else if (status == cppsqlx::JobStatus::Running)
                    {
                        // 1. Cas format "2/5"
                        size_t sepPos = msg.find('/');
                        if (sepPos != std::string::npos && sepPos > 0)
                        {
                            size_t startDigits = sepPos;
                            while (startDigits > 0 && std::isdigit(static_cast<unsigned char>(msg[startDigits - 1])))
                                --startDigits;

                            size_t endDigits = sepPos + 1;
                            while (endDigits < msg.size() && std::isdigit(static_cast<unsigned char>(msg[endDigits])))
                                ++endDigits;

                            if (startDigits < sepPos && endDigits > sepPos + 1)
                            {
                                try
                                {
                                    int cur = std::stoi(msg.substr(startDigits, sepPos - startDigits));
                                    int tot = std::stoi(msg.substr(sepPos + 1, endDigits - (sepPos + 1)));
                                    node.currentStep = cur;
                                    if (tot > 0)
                                        node.totalSteps = tot;
                                }
                                catch (...)
                                {
                                }
                            }
                        }
                        else
                        {
                            // 2. Repli : extrait le premier numéro d'étape mentionné (ex: "Step 2" ou "Étape 2")
                            for (size_t idx = 0; idx < msg.size(); ++idx)
                            {
                                if (std::isdigit(static_cast<unsigned char>(msg[idx])))
                                {
                                    size_t endIdx = idx;
                                    while (endIdx < msg.size() && std::isdigit(static_cast<unsigned char>(msg[endIdx])))
                                        ++endIdx;
                                    try
                                    {
                                        int stepNum = std::stoi(msg.substr(idx, endIdx - idx));
                                        if (stepNum > 0 && (node.totalSteps == 0 || stepNum <= node.totalSteps))
                                            node.currentStep = stepNum;
                                    }
                                    catch (...)
                                    {
                                    }
                                    break;
                                }
                            }
                        }
                    }
                }
            });
        }
        catch (const std::exception& e)
        {
            std::cerr << "[dizui Workflow Erreur] Exception critique : " << e.what() << std::endl;
        }

        m_isWorkflowRunning.store(false); })
        .detach();
}

void Application::loadWorkflowIntoVisualDesigner(const SavedWorkflow &savedWorkflow)
{
    m_workflowNodes.clear();
    m_workflowLinks.clear();

    strncpy(m_activeWorkflowNameBuf, savedWorkflow.name.c_str(), sizeof(m_activeWorkflowNameBuf) - 1);
    m_activeWorkflowNameBuf[sizeof(m_activeWorkflowNameBuf) - 1] = '\0';

    strncpy(m_activeWorkflowDescBuf, savedWorkflow.description.c_str(), sizeof(m_activeWorkflowDescBuf) - 1);
    m_activeWorkflowDescBuf[sizeof(m_activeWorkflowDescBuf) - 1] = '\0';

    m_workflowForEachEnabled = false;
    m_workflowForEachVariableBuf[0] = '\0';
    m_workflowForEachValuesBuf[0] = '\0';
    try
    {
        const auto workflowJson = nlohmann::json::parse(savedWorkflow.jsonPreview);
        const auto &workflowData = workflowJson.contains("workflow") ? workflowJson.at("workflow") : workflowJson;
        if (workflowData.contains("for_each"))
        {
            const auto &loop = workflowData.at("for_each");
            m_workflowForEachEnabled = true;
            const std::string variable = loop.value("variable", "");
            strncpy(m_workflowForEachVariableBuf, variable.c_str(), sizeof(m_workflowForEachVariableBuf) - 1);
            std::string values;
            if (loop.contains("values") && loop.at("values").is_array())
                for (const auto &value : loop.at("values"))
                    if (value.is_string())
                    {
                        if (!values.empty())
                            values.push_back('\n');
                        values += value.get<std::string>();
                    }
            strncpy(m_workflowForEachValuesBuf, values.c_str(), sizeof(m_workflowForEachValuesBuf) - 1);
        }
    }
    catch (const std::exception &)
    {
        // Keep legacy or malformed workflow previews loadable without loop settings.
    }

    if (!savedWorkflow.visualState.is_null() && !savedWorkflow.visualState.empty())
    {
        const auto &vs = savedWorkflow.visualState;
        if (vs.contains("nodes") && vs["nodes"].is_array())
        {
            for (const auto &nJson : vs["nodes"])
            {
                m_workflowNodes.push_back(WorkflowJobNode{
                    nJson.value("id", uintptr_t(0)),
                    nJson.value("taskName", ""),
                    ImVec2(nJson.value("x", 100.0f), nJson.value("y", 100.0f)),
                    true,
                    nJson.value("inputPinId", uintptr_t(0)),
                    nJson.value("outputPinId", uintptr_t(0))});
            }
        }

        if (vs.contains("links") && vs["links"].is_array())
        {
            for (const auto &lJson : vs["links"])
            {
                m_workflowLinks.push_back(WorkflowJobLink{
                    lJson.value("id", uintptr_t(0)),
                    lJson.value("startPinId", uintptr_t(0)),
                    lJson.value("endPinId", uintptr_t(0))});
            }
        }
    }

    m_needsWorkflowCentering = true;
}

void Application::addConsoleLog(const std::string &msg, LogLevel level)
{
    auto now = std::chrono::system_clock::now();
    std::time_t now_c = std::chrono::system_clock::to_time_t(now);
    std::tm tm_now{};
#ifdef _WIN32
    localtime_s(&tm_now, &now_c);
#else
    localtime_r(&now_c, &tm_now);
#endif

    std::ostringstream oss;
    oss << std::put_time(&tm_now, "%H:%M:%S");

    std::lock_guard<std::mutex> lock(m_consoleMutex);
    m_consoleLogs.push_back(ConsoleLogEntry{oss.str(), level, msg});

    // Conservation des 1000 dernières lignes pour garder une interface fluide
    if (m_consoleLogs.size() > 1000)
    {
        m_consoleLogs.pop_front();
    }
}

void Application::renderConsolePanel()
{
    if (!m_showConsolePanel)
        return;

    if (m_consoleDockId != 0)
    {
        ImGui::SetNextWindowDockID(m_consoleDockId, ImGuiCond_FirstUseEver);
    }

    static int s_logSelStart = -1;
    static int s_logSelEnd = -1;
    static bool s_logDragging = false;

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left))
        s_logDragging = false;

    ImGui::SetNextWindowSize(ImVec2(800.0f, 180.0f), ImGuiCond_FirstUseEver);
    std::string consoleTitle = std::string(tr("panel.console")) + "###ConsoleBottomPanel";
    if (ImGui::Begin(consoleTitle.c_str(), &m_showConsolePanel))
    {
        // Mémorise en continu le DockID du panneau inférieur tant qu'il est docké
        ImGuiID currentDockId = ImGui::GetWindowDockID();
        if (currentDockId != 0)
        {
            m_consoleDockId = currentDockId;
        }

        // Barre d'outils supérieure de la console
        if (dizui::icons::smallButton(ICON_LC_TRASH, "###ClearConsoleBtn"))
        {
            std::lock_guard<std::mutex> lock(m_consoleMutex);
            m_consoleLogs.clear();
            s_logSelStart = s_logSelEnd = -1;
            s_logDragging = false;
        }

        ImGui::SameLine();
        std::string autoScrollLabel = std::string(tr("console.auto_scroll")) + "###ConsoleAutoScrollCheck";
        ImGui::Checkbox(autoScrollLabel.c_str(), &m_consoleAutoScroll);

        ImGui::SameLine();
        ImGui::SetNextItemWidth(240.0f);
        ImGui::InputTextWithHint("##ConsoleFilter", tr("console.filter_hint"), m_consoleFilterBuf, IM_ARRAYSIZE(m_consoleFilterBuf));

        ImGui::Separator();

        // Zone défilante des journaux
        ImGui::BeginChild("ConsoleScrollingRegion", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_HorizontalScrollbar);
        {
            std::lock_guard<std::mutex> lock(m_consoleMutex);
            std::string filterStr(m_consoleFilterBuf);

            // Construction de la liste des indices visibles selon le filtre actif
            std::vector<int> visibleIndices;
            visibleIndices.reserve(m_consoleLogs.size());
            for (int i = 0; i < static_cast<int>(m_consoleLogs.size()); ++i)
            {
                if (!filterStr.empty() && m_consoleLogs[i].message.find(filterStr) == std::string::npos)
                    continue;
                visibleIndices.push_back(i);
            }

            const int visibleCount = static_cast<int>(visibleIndices.size());
            if (s_logSelStart >= visibleCount || s_logSelEnd >= visibleCount)
            {
                s_logSelStart = s_logSelEnd = -1;
                s_logDragging = false;
            }

            auto formatFullLogLine = [](const auto &entry) -> std::string
            {
                return "[" + entry.timestamp + "] " + entry.message;
            };

            auto buildSelectedText = [&]() -> std::string
            {
                if (s_logSelStart < 0 || s_logSelEnd < 0)
                    return "";
                int rMin = std::min(s_logSelStart, s_logSelEnd);
                int rMax = std::max(s_logSelStart, s_logSelEnd);
                std::string result;
                for (int vIdx = rMin; vIdx <= rMax && vIdx < visibleCount; ++vIdx)
                {
                    if (vIdx > rMin)
                        result += '\n';
                    result += formatFullLogLine(m_consoleLogs[visibleIndices[vIdx]]);
                }
                return result;
            };

            // Raccourci Ctrl+C / Cmd+C lorsque la console a le focus
            if (ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) &&
                ImGui::GetIO().KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C))
            {
                std::string selectedText = buildSelectedText();
                if (!selectedText.empty())
                    ImGui::SetClipboardText(selectedText.c_str());
            }

            int rMin = std::min(s_logSelStart, s_logSelEnd);
            int rMax = std::max(s_logSelStart, s_logSelEnd);

            for (int vIdx = 0; vIdx < visibleCount; ++vIdx)
            {
                const auto &entry = m_consoleLogs[visibleIndices[vIdx]];
                bool isSelected = (s_logSelStart >= 0 && vIdx >= rMin && vIdx <= rMax);

                ImVec4 textColor = ImVec4(0.88f, 0.90f, 0.94f, 1.0f); // Info (Blanc cassé)
                if (entry.level == LogLevel::Success)
                    textColor = ImVec4(0.35f, 0.85f, 0.45f, 1.0f); // Succès (Vert)
                else if (entry.level == LogLevel::Warning)
                    textColor = ImVec4(0.95f, 0.75f, 0.25f, 1.0f); // Avertissement (Jaune/Ambre)
                else if (entry.level == LogLevel::Error)
                    textColor = ImVec4(0.95f, 0.35f, 0.35f, 1.0f); // Erreur (Rouge)

                ImGui::PushID(vIdx);

                // Selectable pleine largeur sur la ligne pour gérer le surlignage et les clics
                ImGui::Selectable("##LogRowSelectable", isSelected,
                                  ImGuiSelectableFlags_SpanAllColumns | ImGuiSelectableFlags_AllowOverlap);

                // Sélection au clic gauche et glisser-déposer
                if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
                {
                    s_logSelStart = s_logSelEnd = vIdx;
                    s_logDragging = true;
                }
                else if (s_logDragging && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                         ImGui::IsMouseDown(ImGuiMouseButton_Left))
                {
                    s_logSelEnd = vIdx;
                }

                // Clic droit : conserve la sélection si la ligne est incluse, sinon sélectionne la ligne
                if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
                {
                    if (!isSelected)
                        s_logSelStart = s_logSelEnd = vIdx;
                }

                // Menu contextuel au clic droit
                if (ImGui::BeginPopupContextItem("##ConsoleLogContextMenu"))
                {
                    if (ImGui::MenuItem("Copier la sélection", "Ctrl+C"))
                    {
                        std::string selectedText = buildSelectedText();
                        if (!selectedText.empty())
                            ImGui::SetClipboardText(selectedText.c_str());
                    }
                    if (ImGui::MenuItem("Copier la ligne"))
                    {
                        std::string lineStr = formatFullLogLine(entry);
                        ImGui::SetClipboardText(lineStr.c_str());
                    }
                    if (ImGui::MenuItem("Copier uniquement le message"))
                    {
                        ImGui::SetClipboardText(entry.message.c_str());
                    }
                    if (ImGui::MenuItem("Tout copier"))
                    {
                        std::string allText;
                        for (int k = 0; k < visibleCount; ++k)
                        {
                            if (k > 0)
                                allText += '\n';
                            allText += formatFullLogLine(m_consoleLogs[visibleIndices[k]]);
                        }
                        ImGui::SetClipboardText(allText.c_str());
                    }
                    ImGui::EndPopup();
                }

                // Superpose l'horodatage et le message coloré sur la ligne sélectionnable
                ImGui::SameLine(0.0f, 0.0f);
                ImGui::TextDisabled("[%s]", entry.timestamp.c_str());
                ImGui::SameLine();
                ImGui::PushStyleColor(ImGuiCol_Text, textColor);
                ImGui::TextUnformatted(entry.message.c_str());
                ImGui::PopStyleColor();

                ImGui::PopID();
            }

            if (m_consoleAutoScroll && ImGui::GetScrollY() >= ImGui::GetScrollMaxY())
            {
                ImGui::SetScrollHereY(1.0f);
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}
