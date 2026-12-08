#include "Application.hpp"
#include "Localization.hpp"
#include <GLFW/glfw3.h>
#include <imgui_node_editor.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include <filesystem>
#include <algorithm>
#include <cstdio>
#include <system_error>
#include <stdexcept>
#include <type_traits>

namespace ed = ax::NodeEditor;

Application::ProjectHistorySnapshot Application::captureProjectHistorySnapshot()
{
    ed::EditorContext *previousEditor = ed::GetCurrentEditor();
    ProjectHistorySnapshot snapshot;
    if (m_activeProject)
        snapshot.project.emplace(*m_activeProject);
    snapshot.projectName = m_currentProjectName;
    snapshot.projectFilePath = m_currentProjectFilePath;
    snapshot.selectedGateway = m_selectedGateway;
    snapshot.selectedContext = m_selectedContext;
    snapshot.savedQueries = m_savedQueries;
    snapshot.savedTasks = m_savedTasks;
    snapshot.savedWorkflows = m_savedWorkflows;
    snapshot.activeQueryState = captureVisualQueryState();
    snapshot.activeQueryName = m_saveQueryNameBuf;
    snapshot.activeQueryDescription = m_saveQueryDescBuf;

    snapshot.activeWorkflowState["nodes"] = nlohmann::json::array();
    ed::SetCurrentEditor(m_workflowContext);
    for (const auto &node : m_workflowNodes)
    {
        const ImVec2 position = ed::GetNodePosition(node.id);
        snapshot.activeWorkflowState["nodes"].push_back({{"id", node.id},
                                                          {"taskName", node.taskName},
                                                          {"x", position.x},
                                                          {"y", position.y},
                                                          {"inputPinId", node.inputPinId},
                                                          {"outputPinId", node.outputPinId}});
    }
    ed::SetCurrentEditor(nullptr);
    snapshot.activeWorkflowState["links"] = nlohmann::json::array();
    for (const auto &link : m_workflowLinks)
    {
        snapshot.activeWorkflowState["links"].push_back({{"id", link.id},
                                                          {"startPinId", link.startPinId},
                                                          {"endPinId", link.endPinId}});
    }
    snapshot.activeWorkflowName = m_activeWorkflowNameBuf;
    snapshot.activeWorkflowDescription = m_activeWorkflowDescBuf;
    snapshot.workflowForEachEnabled = m_workflowForEachEnabled;
    snapshot.workflowForEachVariable = m_workflowForEachVariableBuf;
    snapshot.workflowForEachValues = m_workflowForEachValuesBuf;
    snapshot.rawSql = m_rawSqlEditorBuf.data();
    ed::SetCurrentEditor(previousEditor);
    return snapshot;
}

void Application::restoreProjectHistorySnapshot(const ProjectHistorySnapshot &snapshot)
{
    m_pendingQueryMoveHistory.reset();
    m_pendingWorkflowMoveHistory.reset();
    if (snapshot.project)
        m_activeProject = std::make_unique<cppsqlx::DataIntegrationProject>(*snapshot.project);
    else
        m_activeProject.reset();

    m_currentProjectName = snapshot.projectName;
    m_currentProjectFilePath = snapshot.projectFilePath;
    m_selectedGateway = snapshot.selectedGateway;
    m_selectedContext = snapshot.selectedContext;
    m_savedQueries = snapshot.savedQueries;
    m_savedTasks = snapshot.savedTasks;
    m_savedWorkflows = snapshot.savedWorkflows;
    if (m_activeProject)
    {
        m_activeProject->tasks().clear();
        m_activeProject->workflows().clear();
        for (const auto &task : m_savedTasks)
            m_activeProject->addTask(task);
        for (const auto &workflow : m_savedWorkflows)
        {
            try
            {
                auto parsed = cppsqlx::Workflow::fromJSON(nlohmann::json::parse(workflow.jsonPreview));
                if (parsed)
                    m_activeProject->addWorkflow(std::move(*parsed));
            }
            catch (const std::exception &)
            {
            }
        }
        m_activeProject->resolveDependencies();
    }

    SavedQuery activeQuery;
    activeQuery.name = snapshot.activeQueryName;
    activeQuery.description = snapshot.activeQueryDescription;
    activeQuery.visualState = snapshot.activeQueryState;
    loadQueryIntoVisualDesigner(activeQuery);

    SavedWorkflow activeWorkflow;
    activeWorkflow.name = snapshot.activeWorkflowName;
    activeWorkflow.description = snapshot.activeWorkflowDescription;
    activeWorkflow.visualState = snapshot.activeWorkflowState;
    loadWorkflowIntoVisualDesigner(activeWorkflow);
    m_workflowForEachEnabled = snapshot.workflowForEachEnabled;
    std::snprintf(m_workflowForEachVariableBuf, sizeof(m_workflowForEachVariableBuf), "%s",
                  snapshot.workflowForEachVariable.c_str());
    std::snprintf(m_workflowForEachValuesBuf, sizeof(m_workflowForEachValuesBuf), "%s",
                  snapshot.workflowForEachValues.c_str());
    std::snprintf(m_rawSqlEditorBuf.data(), m_rawSqlEditorBuf.size(), "%s", snapshot.rawSql.c_str());

    m_queryResultHeaders.clear();
    m_queryResultRows.clear();
    m_executionError.clear();
    m_compiledSQLPreview.clear();
    m_needsWorkflowCentering = false;

    if (GLFWwindow *window = glfwGetCurrentContext())
    {
        const std::string title = m_currentProjectFilePath.empty()
                                      ? "dizui Studio - " + m_currentProjectName
                                      : "dizui Studio - " + m_currentProjectName + " [" + m_currentProjectFilePath + "]";
        glfwSetWindowTitle(window, title.c_str());
    }
}

void Application::recordProjectHistoryAction(const std::string &label, ProjectHistorySnapshot before)
{
    ProjectHistorySnapshot after = captureProjectHistorySnapshot();
    if (m_projectHistoryCursor < m_projectHistory.size())
        m_projectHistory.erase(m_projectHistory.begin() + static_cast<std::ptrdiff_t>(m_projectHistoryCursor),
                               m_projectHistory.end());

    m_projectHistory.push_back(ProjectHistoryEntry{label, std::move(before), std::move(after)});
    m_projectHistoryCursor = m_projectHistory.size();
    if (m_projectHistory.size() > kMaxProjectHistoryEntries)
    {
        m_projectHistory.erase(m_projectHistory.begin());
        --m_projectHistoryCursor;
    }
}

bool Application::undoProjectHistory()
{
    if (m_projectHistoryCursor == 0)
        return false;
    --m_projectHistoryCursor;
    restoreProjectHistorySnapshot(m_projectHistory[m_projectHistoryCursor].before);
    return true;
}

bool Application::redoProjectHistory()
{
    if (m_projectHistoryCursor >= m_projectHistory.size())
        return false;
    restoreProjectHistorySnapshot(m_projectHistory[m_projectHistoryCursor].after);
    ++m_projectHistoryCursor;
    return true;
}

void Application::clearProjectHistory()
{
    m_projectHistory.clear();
    m_projectHistoryCursor = 0;
    m_pendingQueryMoveHistory.reset();
    m_pendingWorkflowMoveHistory.reset();
}

std::string Application::nextUndoLabel() const
{
    return m_projectHistoryCursor > 0 ? m_projectHistory[m_projectHistoryCursor - 1].label : std::string{};
}

std::string Application::nextRedoLabel() const
{
    return m_projectHistoryCursor < m_projectHistory.size() ? m_projectHistory[m_projectHistoryCursor].label : std::string{};
}

nlohmann::json Application::serializeFullProjectToJSON()
{
    nlohmann::json rootJson;

    if (m_activeProject)
    {
        // The editor catalogs are authoritative; sync them on a copy so history
        // snapshots and save preparation never mutate the live project.
        auto projectToSerialize = std::make_unique<cppsqlx::DataIntegrationProject>(*m_activeProject);
        projectToSerialize->tasks().clear();
        projectToSerialize->workflows().clear();
        for (const auto &task : m_savedTasks)
        {
            projectToSerialize->addTask(task);
        }

        for (const auto &wf : m_savedWorkflows)
        {
            nlohmann::json wfJson = nlohmann::json::parse(wf.jsonPreview);
            auto wfRes = cppsqlx::Workflow::fromJSON(wfJson);
            if (!wfRes)
                throw std::runtime_error("Workflow '" + wf.name + "' is invalid: " + wfRes.error());
            projectToSerialize->addWorkflow(std::move(*wfRes));
        }

        // 2. Sérialisation officielle complète (connexions, datasets, requêtes, tâches, jobs, workflows)
        rootJson = projectToSerialize->toJSON();
    }

    // 3. Ajout des métadonnées d'interface et des graphes visuels (positions, broches et câbles)
    nlohmann::json uiState;
    uiState["queries"] = nlohmann::json::array();
    for (const auto &q : m_savedQueries)
    {
        nlohmann::json schemaArr = nlohmann::json::array();
        for (const auto &col : q.outputSchema)
        {
            schemaArr.push_back({{"name", col.name},
                                 {"dataType", col.dataType},
                                 {"isNullable", col.isNullable},
                                 {"isPrimaryKey", col.isPrimaryKey}});
        }

        uiState["queries"].push_back({{"name", q.name},
                                      {"description", q.description},
                                      {"sql", q.sql},
                                      {"folder", q.folder},
                                      {"visual_state", q.visualState},
                                      {"select_json", q.compiledSelectJson},
                                      {"output_schema", std::move(schemaArr)},
                                      {"parameter_names", q.parameterNames}});
    }

    uiState["workflows"] = nlohmann::json::array();
    for (const auto &wf : m_savedWorkflows)
    {
        uiState["workflows"].push_back({{"name", wf.name},
                                        {"description", wf.description},
                                        {"json_preview", wf.jsonPreview},
                                        {"visual_state", wf.visualState}});
    }

    rootJson["dizui_ui_state"] = std::move(uiState);
    return rootJson;
}

bool Application::saveProjectToFile(const std::string &filePath)
{
    if (filePath.empty())
        return false;

    std::unique_ptr<cppsqlx::DataIntegrationProject> originalProject;
    std::filesystem::path tempPath;
    bool hasStagedProject = false;
    try
    {
        const std::filesystem::path p(filePath);
        const std::string projectName = p.stem().string();
        tempPath = p.string() + ".tmp";

        auto projectToSave = m_activeProject
                                 ? std::make_unique<cppsqlx::DataIntegrationProject>(*m_activeProject)
                                 : std::make_unique<cppsqlx::DataIntegrationProject>(projectName, filePath);
        projectToSave->setName(projectName);
        projectToSave->setPath(filePath);
        originalProject = std::move(m_activeProject);
        m_activeProject = std::move(projectToSave);
        hasStagedProject = true;

        std::ofstream outFile(tempPath, std::ios::out | std::ios::trunc);
        if (!outFile.is_open())
        {
            m_activeProject = std::move(originalProject);
            hasStagedProject = false;
            std::cerr << "[dizui Erreur] Impossible d'ouvrir le fichier en écriture : " << filePath << std::endl;
            return false;
        }

        nlohmann::json fullJson = serializeFullProjectToJSON();
        outFile << fullJson.dump(4);
        outFile.flush();
        if (!outFile)
            throw std::runtime_error("Échec pendant l'écriture du fichier temporaire : " + tempPath.string());
        outFile.close();
        if (!outFile)
            throw std::runtime_error("Échec à la fermeture du fichier temporaire : " + tempPath.string());

        std::error_code renameError;
        std::filesystem::rename(tempPath, p, renameError);
        if (renameError)
            throw std::filesystem::filesystem_error("Impossible de remplacer le fichier projet", tempPath, p, renameError);

        m_currentProjectFilePath = filePath;
        m_currentProjectName = projectName;
        originalProject.reset();
        hasStagedProject = false;

        std::string windowTitle = "dizui Studio - " + m_currentProjectName + " [" + m_currentProjectFilePath + "]";
        if (GLFWwindow *currentWin = glfwGetCurrentContext())
        {
            glfwSetWindowTitle(currentWin, windowTitle.c_str());
        }

        std::cout << "[dizui Info] Projet complet sauvegardé dans : " << filePath << std::endl;
        return true;
    }
    catch (const std::exception &e)
    {
        if (hasStagedProject)
            m_activeProject = std::move(originalProject);
        if (!tempPath.empty())
        {
            std::error_code ignored;
            std::filesystem::remove(tempPath, ignored);
        }
        std::cerr << "[dizui Erreur] Échec de la sauvegarde : " << e.what() << std::endl;
        return false;
    }
}

bool Application::loadProjectFromFile(const std::string &filePath)
{
    if (filePath.empty())
        return false;

    try
    {
        std::ifstream inFile(filePath);
        if (!inFile.is_open())
        {
            std::string errMsg = std::string(tr("project.load_open_error")) + " : " + filePath;
            std::cerr << "[dizui] " << errMsg << std::endl;
            addConsoleLog(errMsg, LogLevel::Error);
            return false;
        }

        nlohmann::json rootJson;
        inFile >> rootJson;
        inFile.close();

        // 1. Reconstruction officielle de DataIntegrationProject (connexions, datasets, tâches, workflows)
        auto projRes = cppsqlx::DataIntegrationProject::fromJSON(rootJson);
        if (!projRes.has_value())
        {
            std::string errMsg = std::string(tr("project.load_invalid_json")) + " : " + projRes.error();
            std::cerr << "[dizui] " << errMsg << std::endl;
            addConsoleLog(errMsg, LogLevel::Error);
            return false;
        }

        auto loadedProject = std::make_unique<cppsqlx::DataIntegrationProject>(std::move(*projRes));
        loadedProject->setPath(filePath);
        loadedProject->resolveDependencies();

        // Assainissement des passerelles logiques dont le nom interne serait vide après fromJSON
        for (auto &[gwKey, gwObj] : loadedProject->logicalConnections())
        {
            if (gwObj.name().empty() && !gwKey.empty())
            {
                gwObj.setName(gwKey);
            }
        }

        std::vector<SavedQuery> loadedQueries;
        std::vector<cppsqlx::Task> loadedTasks;
        std::vector<SavedWorkflow> loadedWorkflows;

        // 3. Repeuplement des tâches depuis m_activeProject
        for (const auto &[tName, taskObj] : loadedProject->tasks())
        {
            loadedTasks.push_back(taskObj);
        }

        // 4. Restauration des requêtes et workflows avec leurs graphes visuels et JSON compilés
        if (rootJson.contains("dizui_ui_state"))
        {
            const auto &uiState = rootJson["dizui_ui_state"];

            if (uiState.contains("queries") && uiState["queries"].is_array())
            {
                for (const auto &qJson : uiState["queries"])
                {
                    SavedQuery sq;
                    sq.name = qJson.value("name", "Requete");
                    sq.description = qJson.value("description", "");
                    sq.sql = qJson.value("sql", "");
                    sq.folder = qJson.value("folder", loadedProject->getQueryFolder(sq.name));
                    if (!sq.folder.empty())
                    {
                        loadedProject->setQueryFolder(sq.name, sq.folder);
                    }

                    if (qJson.contains("visual_state"))
                        sq.visualState = qJson["visual_state"];
                    if (qJson.contains("select_json"))
                        sq.compiledSelectJson = qJson["select_json"];
                    sq.parameterNames = qJson.value("parameter_names", std::vector<std::string>{});

                    if (qJson.contains("output_schema") && qJson["output_schema"].is_array())
                    {
                        for (const auto &colJson : qJson["output_schema"])
                        {
                            cppsqlx::ColumnMetadata cm;
                            cm.name = colJson.value("name", "");
                            cm.dataType = colJson.value("dataType", "any");
                            cm.isNullable = colJson.value("isNullable", true);
                            cm.isPrimaryKey = colJson.value("isPrimaryKey", false);
                            sq.outputSchema.push_back(std::move(cm));
                        }
                    }

                    loadedQueries.push_back(std::move(sq));
                }
            }

            if (uiState.contains("workflows") && uiState["workflows"].is_array())
            {
                for (const auto &wfJson : uiState["workflows"])
                {
                    SavedWorkflow swf;
                    swf.name = wfJson.value("name", "Workflow");
                    swf.description = wfJson.value("description", "");
                    swf.jsonPreview = wfJson.value("json_preview", "");
                    if (wfJson.contains("visual_state"))
                        swf.visualState = wfJson["visual_state"];
                    loadedWorkflows.push_back(std::move(swf));
                }
            }
        }

        // 5. Repli : si m_savedWorkflows est encore vide, reconstruction depuis m_activeProject->workflows()
        if (loadedWorkflows.empty() && !loadedProject->workflows().empty())
        {
            for (const auto &[wfKey, wfObj] : loadedProject->workflows())
            {
                SavedWorkflow swf;
                swf.name = wfObj.name().empty() ? wfKey : wfObj.name();
                swf.description = wfObj.context().description_;
                swf.jsonPreview = wfObj.toJSON().dump(4);

                nlohmann::json vs;
                vs["nodes"] = nlohmann::json::array();
                vs["links"] = nlohmann::json::array();

                uintptr_t baseId = 2000;
                for (const auto &jobPtr : wfObj.jobs())
                {
                    if (!jobPtr)
                        continue;
                    uintptr_t nid = baseId++;

                    vs["nodes"].push_back({{"id", nid},
                                           {"taskName", jobPtr->name()},
                                           {"x", static_cast<float>(jobPtr->x())},
                                           {"y", static_cast<float>(jobPtr->y())},
                                           {"inputPinId", nid * 10},
                                           {"outputPinId", (nid * 10) + 1}});
                }

                swf.visualState = std::move(vs);
                loadedWorkflows.push_back(std::move(swf));
            }
        }

        // Core-format projects may contain queries without the editor extension.
        if (loadedQueries.empty())
        {
            for (const auto &[queryName, queryVariant] : loadedProject->queries())
            {
                SavedQuery sq;
                sq.name = queryName;
                sq.folder = loadedProject->getQueryFolder(queryName);
                std::visit([&sq](const auto &query)
                           {
                               sq.sql = query.toSQL();
                               using QueryType = std::decay_t<decltype(query)>;
                               if constexpr (std::is_same_v<QueryType, cppsqlx::SelectQuery>)
                                   sq.compiledSelectJson = query.toJSON();
                           }, queryVariant);
                loadedQueries.push_back(std::move(sq));
            }
        }

        m_activeProject = std::move(loadedProject);
        clearProjectHistory();
        m_currentProjectFilePath = filePath;
        m_currentProjectName = m_activeProject->name();
        m_savedQueries = std::move(loadedQueries);
        m_savedTasks = std::move(loadedTasks);
        m_savedWorkflows = std::move(loadedWorkflows);
        m_visualQueryNodes.clear();
        m_visualQueryLinks.clear();
        m_visualQueryPredicates.clear();
        m_projectionItems.clear();
        m_hasProjectionNode = false;
        m_workflowNodes.clear();
        m_workflowLinks.clear();
        m_workflowForEachEnabled = false;
        m_workflowForEachVariableBuf[0] = '\0';
        m_workflowForEachValuesBuf[0] = '\0';
        m_selectedGateway.clear();
        m_selectedContext.clear();

        std::string windowTitle = "dizui Studio - " + m_currentProjectName + " [" + m_currentProjectFilePath + "]";
        if (GLFWwindow *currentWin = glfwGetCurrentContext())
        {
            glfwSetWindowTitle(currentWin, windowTitle.c_str());
        }

        std::string okMsg = std::string(tr("project.load_success")) + " : " + m_currentProjectName;
        std::cout << "[dizui Info] " << okMsg << std::endl;
        addConsoleLog(okMsg, LogLevel::Success);
        return true;
    }
    catch (const std::exception &e)
    {
        std::string errMsg = std::string(tr("project.load_exception")) + " : " + e.what();
        std::cerr << "[dizui] " << errMsg << std::endl;
        addConsoleLog(errMsg, LogLevel::Error);
        return false;
    }
}

void Application::createNewProject(const std::string &projectName)
{
    clearProjectHistory();
    m_activeProject = std::make_unique<cppsqlx::DataIntegrationProject>();
    m_activeProject->setName(projectName);

    m_currentProjectName = projectName;
    m_currentProjectFilePath = "";
    // ... reste de la méthode inchangé ...

    m_selectedGateway = "";
    m_selectedContext = "";

    // Réinitialisation des catalogues
    m_savedQueries.clear();
    m_savedTasks.clear();
    m_savedWorkflows.clear();

    // Nettoyage du Query Designer
    m_visualQueryNodes.clear();
    m_visualQueryLinks.clear();
    m_visualQueryPredicates.clear();
    m_projectionItems.clear();
    m_hasProjectionNode = false;
    m_queryResultHeaders.clear();
    m_queryResultRows.clear();
    m_executionError = "";
    m_compiledSQLPreview = "";

    // Nettoyage du Workflow Designer
    m_workflowNodes.clear();
    m_workflowLinks.clear();
    m_workflowForEachEnabled = false;
    m_workflowForEachVariableBuf[0] = '\0';
    m_workflowForEachValuesBuf[0] = '\0';
    strncpy(m_activeWorkflowNameBuf, "Mon_Workflow", sizeof(m_activeWorkflowNameBuf) - 1);
    m_activeWorkflowNameBuf[sizeof(m_activeWorkflowNameBuf) - 1] = '\0';
    memset(m_activeWorkflowDescBuf, 0, sizeof(m_activeWorkflowDescBuf));
    m_compiledWorkflowJson = "";

    {
        std::lock_guard<std::mutex> lock(m_workflowStatusMutex);
        m_liveJobStatuses.clear();
        m_liveJobMessages.clear();
    }

    // Mise à jour du titre de la fenêtre
    std::string windowTitle = "dizui Studio - " + m_currentProjectName + " [Non enregistré]";
    if (GLFWwindow *currentWin = glfwGetCurrentContext())
    {
        glfwSetWindowTitle(currentWin, windowTitle.c_str());
    }
}
