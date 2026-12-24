#include "Application.hpp"
#include "UiModalHelpers.hpp"
#include <Localization.hpp>
#include "IconsLucide.hpp"
#include "IconStyle.hpp"
#include <algorithm>
#include <cstring>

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
        std::string dname = dir.path().filename().string();
        if (dizui::icons::selectable(ICON_LC_FOLDER, dname.c_str(), ("###Dir_" + dname).c_str(), false, ImGuiSelectableFlags_AllowDoubleClick))
        {
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
                m_browserCurrentDir = dir.path();
        }
    }

    for (const auto &file : files)
    {
        std::string fname = file.path().filename().string();
        bool isSelected = (std::string(m_projectFileNameBuf) == fname);
        if (dizui::icons::selectable(ICON_LC_FILE_TEXT, fname.c_str(), ("###File_" + fname).c_str(), isSelected, ImGuiSelectableFlags_AllowDoubleClick))
        {
            dizui::ui::copyStringToBuffer(m_projectFileNameBuf, fname);
            if (allowDoubleClickOpen && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                if (loadProjectFromFile(file.path().string()))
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
    dizui::ui::renderSimpleRenameModal(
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

    dizui::ui::renderSimpleRenameModal(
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
