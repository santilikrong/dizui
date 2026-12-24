#include "Application.hpp"
#include "UiModalHelpers.hpp"
#include <Localization.hpp>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>

namespace
{
    bool isDropStep(const cppsqlx::UnitSelect &unit)
    {
        return std::holds_alternative<cppsqlx::DropTableQuery>(unit.query);
    }

    bool isTruncateStep(const cppsqlx::UnitSelect &unit)
    {
        return std::holds_alternative<cppsqlx::TruncateTableQuery>(unit.query);
    }

    bool isMaintenanceStep(const cppsqlx::UnitSelect &unit)
    {
        return isDropStep(unit) || isTruncateStep(unit);
    }

    cppsqlx::UnitSelect makeMaintenanceUnit(const cppsqlx::UnitSelect &source)
    {
        cppsqlx::UnitSelect maintUnit{};
        maintUnit.name = source.name;
        maintUnit.quoted = source.quoted;
        maintUnit.parameterVariables = source.parameterVariables;
        return maintUnit;
    }

    std::string makeUniqueTaskCopyName(const std::string &baseName, const std::vector<cppsqlx::Task> &savedTasks)
    {
        std::string candidate = baseName;
        int suffix = 2;
        while (std::any_of(savedTasks.begin(), savedTasks.end(),
                           [&candidate](const cppsqlx::Task &t)
                           { return t.name() == candidate; }))
        {
            candidate = baseName + "_" + std::to_string(suffix++);
        }
        return candidate;
    }

    cppsqlx::Task cloneTaskWithSteps(const std::string &newName, const cppsqlx::Task &source)
    {
        cppsqlx::Task cloned(newName);
        for (const auto &[stepId, unit] : source.steps())
            cloned.addStep(stepId, unit);
        return cloned;
    }

    std::string buildTaskTooltip(const cppsqlx::Task &task)
    {
        std::string tooltipTxt = std::string(tr("explorer.pipeline_prefix")) + " : " + task.name() + "\n" + tr("explorer.seq_steps_label");
        if (task.steps().empty())
        {
            tooltipTxt += std::string("\n   ") + tr("explorer.no_steps_item");
            return tooltipTxt;
        }

        for (const auto &[stepId, unit] : task.steps())
        {
            std::string stepDesc = unit.name;
            if (isDropStep(unit))
                stepDesc = "DROP TABLE IF EXISTS " + unit.name;
            else if (isTruncateStep(unit))
                stepDesc = "TRUNCATE TABLE " + unit.name;
            tooltipTxt += "\n   [" + std::string(tr("task.step_prefix")) + " " + std::to_string(stepId) + "] -> " + stepDesc;
        }
        return tooltipTxt;
    }

    int detectPreStepMaintenanceMode(const std::vector<cppsqlx::UnitSelect> &units, int stepIndex)
    {
        if (stepIndex <= 0 || units[stepIndex - 1].name != units[stepIndex].name)
            return 0;
        if (isTruncateStep(units[stepIndex - 1]))
            return 1;
        if (isDropStep(units[stepIndex - 1]))
            return 2;
        return 0;
    }

    void applyPreStepMaintenanceAction(std::vector<cppsqlx::UnitSelect> &units, int targetIdx, int maintMode)
    {
        if (targetIdx < 0 || targetIdx >= static_cast<int>(units.size()) || maintMode < 0)
            return;

        const std::string targetTableName = units[targetIdx].name;

        // 1. Retire d'abord toute étape Drop ou Truncate contiguë placée juste avant
        int insertPos = targetIdx;
        while (insertPos > 0 &&
               units[insertPos - 1].name == targetTableName &&
               isMaintenanceStep(units[insertPos - 1]))
        {
            units.erase(units.begin() + (insertPos - 1));
            --insertPos;
        }

        // 2. Insère la nouvelle étape si Truncate (1) ou Drop (2) est sélectionné
        if (maintMode == 1)
        {
            cppsqlx::UnitSelect truncateUnit = makeMaintenanceUnit(units[insertPos]);
            truncateUnit.convertToTruncateTable(false, false);
            units.insert(units.begin() + insertPos, std::move(truncateUnit));
        }
        else if (maintMode == 2)
        {
            cppsqlx::UnitSelect dropUnit = makeMaintenanceUnit(units[insertPos]);
            dropUnit.convertToDropTable(true);
            units.insert(units.begin() + insertPos, std::move(dropUnit));
        }
    }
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

void Application::renderExplorerTaskRow(const cppsqlx::Task &task, std::string &outTaskToDuplicate)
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
            dizui::ui::copyStringToBuffer(m_editTaskNameBuf, task.name());
            m_showRenameTaskModal = true;
        }

        if (dizui::icons::menuItem(ICON_LC_COPY, tr("explorer.ctx_duplicate")))
            outTaskToDuplicate = task.name();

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
        ImGui::SetItemTooltip("%s", buildTaskTooltip(task).c_str());

    ImGui::PopID();
}

void Application::duplicateSavedTask(const std::string &taskName)
{
    auto it = std::find_if(m_savedTasks.begin(), m_savedTasks.end(),
                           [&taskName](const cppsqlx::Task &t)
                           { return t.name() == taskName; });
    if (it == m_savedTasks.end())
        return;

    auto historyBefore = captureProjectHistorySnapshot();
    std::string baseCopyName = taskName + tr("explorer.copy_suffix");
    std::string copyName = makeUniqueTaskCopyName(baseCopyName, m_savedTasks);
    m_savedTasks.push_back(cloneTaskWithSteps(copyName, *it));
    recordProjectHistoryAction(tr("history.duplicate_task"), std::move(historyBefore));
}

void Application::renderExplorerTasks()
{
    ImGui::PushID("TasksHeaderNode");
    std::string tasksRootLabel = std::string(tr("explorer.tasks_root")) + "###TasksTree";
    bool tasksOpen = renderExplorerTreeNode(tasksRootLabel.c_str());

    if (ImGui::BeginPopupContextItem("TasksContextMenu", ImGuiPopupFlags_MouseButtonRight))
    {
        if (dizui::icons::selectable(ICON_LC_PLUS_CIRCLE, tr("explorer.ctx_new_task"), "###CreateTask"))
        {
            m_showCreateTaskModal = true;
            m_selectedQueryIndexForTask = -1;
            m_selectedTargetTypeIndex = 0;
            m_truncateBeforeInsert = false;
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
                renderExplorerTaskRow(task, taskToDuplicate);

            // Traitement différé de la duplication hors de la boucle
            if (!taskToDuplicate.empty())
                duplicateSavedTask(taskToDuplicate);
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
}

void Application::renderTaskManagementModals()
{
    renderEditTaskStepsModal();
    renderRenameTaskModal();
    renderDeleteTaskModal();
}

void Application::renderEditTaskAddStepSection()
{
    ImGui::Text("%s", tr("edit_task.add_step_label"));
    static int s_editTaskQueryIdx = 0;
    static std::array<char, 256> s_editTaskNewStepName{};

    if (m_savedQueries.empty())
    {
        ImGui::TextDisabled("  %s", tr("edit_task.no_saved_queries"));
        return;
    }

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

void Application::renderEditTaskStepRow(int index, int &outMoveUp, int &outMoveDown, int &outRemoveIdx, int &outMaintTargetIdx, int &outMaintMode)
{
    ImGui::PushID(index);
    auto &unit = m_editTaskUnits[index];
    const bool dropStep = isDropStep(unit);
    const bool truncateStep = isTruncateStep(unit);
    const bool maintenanceStep = (dropStep || truncateStep);

    if (dropStep)
    {
        ImGui::TextColored(ImVec4(0.95f, 0.65f, 0.25f, 1.0f), "[%s %d]  DROP TABLE IF EXISTS %s",
                           tr("task.step_prefix"), index + 1, unit.name.c_str());
    }
    else if (truncateStep)
    {
        ImGui::TextColored(ImVec4(0.95f, 0.80f, 0.30f, 1.0f), "[%s %d]  TRUNCATE TABLE %s",
                           tr("task.step_prefix"), index + 1, unit.name.c_str());
    }
    else
    {
        ImGui::Text("[%s %d]  %s", tr("task.step_prefix"), index + 1, unit.name.c_str());
    }

    // Contrôles de cible et de maintenance avant exécution (uniquement sur les étapes non-maintenance)
    if (!maintenanceStep)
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
                outMaintTargetIdx = index;
                outMaintMode = 0;
            }
        }

        if (unit.targetType == cppsqlx::TargetType::Table)
        {
            int currentMaintMode = detectPreStepMaintenanceMode(m_editTaskUnits, index);
            const char *maintLabels[] = {"Rien", "Truncate avant", "Drop avant"};
            ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 270.0f);
            ImGui::SetNextItemWidth(160.0f);
            if (ImGui::Combo("##PreStepAction", &currentMaintMode, maintLabels, IM_ARRAYSIZE(maintLabels)))
            {
                outMaintTargetIdx = index;
                outMaintMode = currentMaintMode;
            }
        }
    }

    ImGui::SameLine(ImGui::GetWindowContentRegionMax().x - 95.0f);
    if (dizui::icons::smallButton(ICON_LC_ARROW_UP, "###MoveStepUp") && index > 0)
        outMoveUp = index;
    ImGui::SameLine();
    if (dizui::icons::smallButton(ICON_LC_ARROW_DOWN, "###MoveStepDown") && index + 1 < static_cast<int>(m_editTaskUnits.size()))
        outMoveDown = index;
    ImGui::SameLine();
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.95f, 0.35f, 0.35f, 1.0f));
    if (dizui::icons::smallButton(ICON_LC_TRASH, "###RemoveTaskStep"))
        outRemoveIdx = index;
    ImGui::PopStyleColor();

    ImGui::PopID();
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

    renderEditTaskAddStepSection();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    // Liste ordonnée des étapes existantes
    ImGui::Text("%s (%d %s) :", tr("edit_task.sequence_label"), static_cast<int>(m_editTaskUnits.size()), tr("edit_task.steps_unit"));
    ImGui::BeginChild("EditTaskStepsZone", ImVec2(-1.0f, 230.0f), true);

    int moveUp = -1;
    int moveDown = -1;
    int removeIdx = -1;
    int maintChangeTargetIdx = -1;
    int maintChangeMode = -1;

    for (int i = 0; i < static_cast<int>(m_editTaskUnits.size()); ++i)
        renderEditTaskStepRow(i, moveUp, moveDown, removeIdx, maintChangeTargetIdx, maintChangeMode);

    if (maintChangeTargetIdx >= 0 && maintChangeMode >= 0)
        applyPreStepMaintenanceAction(m_editTaskUnits, maintChangeTargetIdx, maintChangeMode);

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
                *it = cloneTaskWithSteps(newName, *it);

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

    if (m_selectedTargetTypeIndex == 0)
    {
        ImGui::Spacing();
        ImGui::TextDisabled("%s", tr("task.write_strategy_label"));
        ImGui::RadioButton(tr("task.strategy_ctas"), &m_tableOperationMode, 0);
        ImGui::SameLine();
        ImGui::RadioButton(tr("task.strategy_insert"), &m_tableOperationMode, 1);

        if (m_tableOperationMode == 1)
            ImGui::Checkbox(tr("task.truncate_before_insert"), &m_truncateBeforeInsert);
        else
            m_truncateBeforeInsert = false;
        ImGui::Spacing();
    }
    else
    {
        m_truncateBeforeInsert = false;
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

    const bool isStepValid = (std::strlen(m_newTaskStepNameBuf) > 0) && (m_selectedQueryIndexForTask >= 0);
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
                if (m_truncateBeforeInsert)
                {
                    cppsqlx::UnitSelect truncateUnit = makeMaintenanceUnit(currentUnit);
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
        m_truncateBeforeInsert = false;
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
            else if (isDropStep(unit))
                typeStr = "DROP";
            else if (isTruncateStep(unit))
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

    const float panelHeight = ImGui::GetContentRegionAvail().y - 45.0f;
    const float formPanelWidth = 410.0f;
    const float previewPanelWidth = ImGui::GetContentRegionAvail().x - formPanelWidth - ImGui::GetStyle().ItemSpacing.x;

    renderTaskStepBuilderPanel(formPanelWidth, panelHeight);
    ImGui::SameLine();
    renderTaskStepsPreviewPanel(previewPanelWidth, panelHeight);

    ImGui::Separator();
    const float availX = ImGui::GetContentRegionAvail().x;
    ImGui::SetCursorPosX(availX - 240.0f);

    if (ImGui::Button(tr("btn.cancel"), ImVec2(100.0f, 0.0f)))
    {
        m_workingTaskContext = cppsqlx::Task();
        m_truncateBeforeInsert = false;
        m_showCreateTaskModal = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();

    const bool isTaskReady = (std::strlen(m_newTaskNameBuf) > 0) && (!m_workingTaskContext.steps().empty());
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
        m_truncateBeforeInsert = false;
        m_showCreateTaskModal = false;
        ImGui::CloseCurrentPopup();
    }

    if (!isTaskReady)
        ImGui::EndDisabled();

    ImGui::EndPopup();
}
